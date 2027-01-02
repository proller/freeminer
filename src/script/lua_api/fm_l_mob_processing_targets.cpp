// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <string_view>

#include "exceptions.h"
#include "inventory.h"
#include "itemdef.h"

namespace
{
void addNumericField(lua_State *L, int table, const std::string &name, lua_Number amount)
{
	lua_getfield(L, table, name.c_str());
	const lua_Number current = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	lua_pushnumber(L, current + amount);
	lua_setfield(L, table, name.c_str());
}

lua_Number numericField(lua_State *L, int table, const std::string &name)
{
	lua_getfield(L, table, name.c_str());
	const lua_Number value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	return value;
}

bool itemRegistered(lua_State *L, const std::string &name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name.c_str());
	const bool exists = !lua_isnil(L, -1);
	lua_pop(L, 2);
	return exists;
}

bool recipeCyclic(lua_State *L, int recipe, const std::set<std::string> &visiting)
{
	if (recipe < 0 && recipe > LUA_REGISTRYINDEX)
		recipe = lua_gettop(L) + recipe + 1;
	lua_pushnil(L);
	while (lua_next(L, recipe)) {
		const bool cyclic = lua_type(L, -2) == LUA_TSTRING &&
							visiting.count(lua_tostring(L, -2)) != 0;
		lua_pop(L, 1);
		if (cyclic) {
			lua_pop(L, 1);
			return true;
		}
	}
	return false;
}

bool processingRecipeExists(lua_State *L, int api, int recipe, const std::string &output)
{
	lua_getfield(L, api, "find_processing_recipe");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, recipe);
	lua_pushlstring(L, output.data(), output.size());
	lua_pushinteger(L, 1);
	lua_call(L, 3, 1);
	const bool found = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return found;
}

int recipeOptions(lua_State *L, int context, const std::string &name)
{
	lua_getfield(L, context, "recipe_options");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushlstring(L, name.data(), name.size());
	lua_getfield(L, context, "village");
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	return lua_gettop(L);
}

void addTargetRecursive(lua_State *L, int context, const std::string &name,
		lua_Number count, int depth, bool include_item, int preferred_recipe,
		std::set<std::string> &visiting)
{
	if (name.empty() || !std::isfinite(count) || count <= 0 || visiting.count(name))
		return;
	const int base = lua_gettop(L);
	lua_getfield(L, context, "job_targets");
	const int targets = lua_gettop(L);
	lua_getfield(L, context, "stock_remaining");
	const int stock_remaining = lua_gettop(L);
	lua_getfield(L, context, "api");
	const int api = lua_gettop(L);
	const int options = recipeOptions(L, context, name);
	const std::size_t option_count = options ? lua_objlen(L, options) : 0;
	if (depth > 0 && option_count > 0) {
		bool has_acyclic_option = false;
		for (std::size_t index = 1; index <= option_count; ++index) {
			lua_rawgeti(L, options, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1) && !recipeCyclic(L, -1, visiting))
				has_acyclic_option = true;
			lua_pop(L, 1);
			if (has_acyclic_option)
				break;
		}
		if (!has_acyclic_option) {
			lua_settop(L, base);
			return;
		}
	}
	if (include_item)
		addNumericField(L, targets, name, count);
	const lua_Number available = numericField(L, stock_remaining, name);
	const lua_Number satisfied = std::min(count, available);
	lua_pushnumber(L, available - satisfied);
	lua_setfield(L, stock_remaining, name.c_str());
	const lua_Number missing = count - satisfied;
	if (name == "farming:cotton" && itemRegistered(L, "farming:seed_cotton"))
		lua_pushnumber(L,
				std::max<lua_Number>(numericField(L, targets, "farming:seed_cotton"), 1));
	if (name == "farming:cotton" && itemRegistered(L, "farming:seed_cotton"))
		lua_setfield(L, targets, "farming:seed_cotton");
	if (missing <= 0 || depth >= 6 || !options) {
		lua_settop(L, base);
		return;
	}

	lua_getfield(L, context, "village");
	const int village = lua_gettop(L);
	lua_getfield(L, village, "building_wood");
	const bool has_preferred =
			!lua_isnil(L, -1) && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	const std::string preferred =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	int selected = 0;
	if (preferred_recipe > 0 && lua_istable(L, preferred_recipe) &&
			!recipeCyclic(L, preferred_recipe, visiting) &&
			processingRecipeExists(L, api, preferred_recipe, name))
		selected = preferred_recipe;
	for (std::size_t index = 1; !selected && index <= option_count; ++index) {
		lua_rawgeti(L, options, static_cast<lua_Integer>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int option = lua_gettop(L);
		bool preferred_input = !has_preferred;
		if (has_preferred) {
			lua_getfield(L, option, preferred.c_str());
			preferred_input = !lua_isnil(L, -1);
			lua_pop(L, 1);
		}
		const bool useful_output = preferred_input || name == "default:torch" ||
								   name == "stairs:stair_cobble";
		if (useful_output && !recipeCyclic(L, option, visiting) &&
				processingRecipeExists(L, api, option, name))
			selected = option;
		if (!selected)
			lua_pop(L, 1);
	}
	for (std::size_t index = 1; !selected && index <= option_count; ++index) {
		lua_rawgeti(L, options, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1) && !recipeCyclic(L, -1, visiting))
			selected = lua_gettop(L);
		else
			lua_pop(L, 1);
	}
	if (!selected) {
		lua_settop(L, base);
		return;
	}

	visiting.insert(name);
	lua_getfield(L, context, "furnace_outputs");
	lua_getfield(L, -1, name.c_str());
	const bool furnace_output = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	if (furnace_output && itemRegistered(L, "default:wood"))
		addTargetRecursive(
				L, context, "default:wood", missing, depth + 1, true, 0, visiting);
	lua_pushnil(L);
	while (lua_next(L, selected)) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_isnumber(L, -1)) {
			const std::string input(lua_tostring(L, -2));
			const lua_Number amount = lua_tonumber(L, -1);
			addTargetRecursive(
					L, context, input, amount * missing, depth + 1, true, 0, visiting);
		}
		lua_pop(L, 1);
	}
	visiting.erase(name);
	lua_settop(L, base);
}
} // namespace

int ModApiFmMob::l_native_mob_processing_target_context(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || lua_type(L, 6) != LUA_TFUNCTION) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 16, "processing target context stack");
	lua_newtable(L);
	const int context = lua_gettop(L);
	static constexpr const char *names[] = {
			"", "api", "village", "stock", "locks", "furnace_outputs", "recipe_options"};
	for (int index = 1; index <= 6; ++index) {
		lua_pushvalue(L, index);
		lua_setfield(L, context, names[index]);
	}
	lua_newtable(L);
	lua_setfield(L, context, "job_targets");
	lua_newtable(L);
	const int stock_remaining = lua_gettop(L);
	for (std::size_t index = 1, count = lua_objlen(L, 3); index <= count; ++index) {
		lua_rawgeti(L, 4, static_cast<lua_Integer>(index));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (locked)
			continue;
		lua_rawgeti(L, 3, static_cast<lua_Integer>(index));
		if (lua_type(L, -1) == LUA_TSTRING) {
			ItemStack stack;
			try {
				stack.deSerialize(lua_tostring(L, -1), getGameDef(L)->idef());
			} catch (const SerializationError &) {
				stack.clear();
			}
			if (!stack.empty())
				addNumericField(L, stock_remaining, stack.name, stack.count);
		}
		lua_pop(L, 1);
	}
	lua_setfield(L, context, "stock_remaining");
	return 1;
}

int ModApiFmMob::l_native_mob_processing_add_target(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3) ||
			!std::isfinite(lua_tonumber(L, 3)) || lua_tonumber(L, 3) <= 0) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 48, "processing target expansion stack");
	const int context = 1;
	const std::size_t name_length = lua_objlen(L, 2);
	std::size_t length = 0;
	const char *name_data = lua_tolstring(L, 2, &length);
	const std::string name(name_data, length);
	const int depth = lua_isnumber(L, 4) ? static_cast<int>(lua_tointeger(L, 4)) : 0;
	const bool include_item = lua_toboolean(L, 5) != 0;
	const int preferred_recipe = lua_istable(L, 6) ? 6 : 0;
	if (depth < 0 || depth > 6 || name_length > 64) {
		lua_pushnil(L);
		return 1;
	}
	std::set<std::string> visiting;
	addTargetRecursive(L, context, name, lua_tonumber(L, 3), depth, include_item,
			preferred_recipe, visiting);
	lua_getfield(L, context, "job_targets");
	return 1;
}

int ModApiFmMob::l_native_mob_processing_add_village_targets(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2))
		return 0;
	luaL_checkstack(L, 32, "village processing target expansion stack");
	const int context = 1;
	const int bills = 2;
	lua_getfield(L, context, "village");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	for (std::size_t bill_index = 1, bill_count = lua_objlen(L, bills);
			bill_index <= bill_count; ++bill_index) {
		lua_rawgeti(L, bills, static_cast<lua_Integer>(bill_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bill = lua_gettop(L);
		lua_getfield(L, bill, "actor");
		const bool actor_matches = lua_equal(L, -1, setup_actor);
		lua_pop(L, 1);
		if (actor_matches) {
			lua_pushnil(L);
			while (lua_next(L, bill)) {
				if (lua_type(L, -2) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -2)) != "actor" &&
						std::string_view(lua_tostring(L, -2)) != "project" &&
						lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0) {
					std::size_t length = 0;
					const char *name = lua_tolstring(L, -2, &length);
					std::set<std::string> visiting;
					addTargetRecursive(L, context, std::string(name, length),
							lua_tonumber(L, -1), 0, false, 0, visiting);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "residents");
	lua_Integer population = 0;
	if (lua_istable(L, -1)) {
		const int residents = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents)) {
			++population;
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "stock_targets");
	if (lua_istable(L, -1)) {
		const int stock_targets = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, stock_targets)) {
			if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
				const int target = lua_gettop(L);
				const std::string name(lua_tostring(L, -2));
				const int options = recipeOptions(L, context, name);
				if (options) {
					lua_pop(L, 1);
					lua_getfield(L, target, "base");
					const lua_Number base = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
					lua_pop(L, 1);
					lua_getfield(L, target, "per_resident");
					const lua_Number per_resident =
							lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
					lua_pop(L, 1);
					const lua_Number desired = base + per_resident * population;
					if (std::isfinite(desired) && desired > 0) {
						std::set<std::string> visiting;
						addTargetRecursive(
								L, context, name, desired, 0, false, 0, visiting);
					}
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_settop(L, 2);
	return 0;
}

int ModApiFmMob::l_native_mob_processing_stock_counts(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_newtable(L);
		return 1;
	}
	luaL_checkstack(L, 8, "processing stock count stack");
	const int stock = 1;
	const int locks = lua_istable(L, 2) ? 2 : 0;
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	lua_newtable(L);
	const int counts = lua_gettop(L);
	for (std::size_t index = 1, count = lua_objlen(L, stock); index <= count; ++index) {
		if (locks) {
			lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
			const bool locked = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (locked)
				continue;
		}
		lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
		if (lua_type(L, -1) == LUA_TSTRING) {
			ItemStack stack;
			try {
				stack.deSerialize(lua_tostring(L, -1), itemdef);
			} catch (const SerializationError &) {
				stack.clear();
			}
			if (!stack.empty())
				addNumericField(L, counts, stack.name, stack.count);
		}
		lua_pop(L, 1);
	}
	return 1;
}

namespace
{
bool itemIsHoe(lua_State *L, int api, int value)
{
	lua_getfield(L, api, "is_farming_hoe");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

bool residentHasHoe(lua_State *L, int api, int village_id, int resident_id, int resident)
{
	lua_getfield(L, resident, "inventory");
	if (lua_istable(L, -1)) {
		const int inventory = lua_gettop(L);
		for (std::size_t index = 1, count = lua_objlen(L, inventory); index <= count;
				++index) {
			lua_rawgeti(L, inventory, static_cast<lua_Integer>(index));
			const bool has_hoe = itemIsHoe(L, api, -1);
			lua_pop(L, 1);
			if (has_hoe) {
				lua_pop(L, 1);
				return true;
			}
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, api, "get_active_resident");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	lua_call(L, 2, 1);
	if (!lua_istable(L, -1) && lua_type(L, -1) != LUA_TUSERDATA) {
		lua_pop(L, 1);
		return false;
	}
	const int object = lua_gettop(L);
	lua_getfield(L, object, "get_wielded_item");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return false;
	}
	lua_pushvalue(L, object);
	lua_call(L, 1, 1);
	const bool has_hoe = itemIsHoe(L, api, -1);
	lua_pop(L, 2);
	return has_hoe;
}
} // namespace

int ModApiFmMob::l_native_mob_processing_has_hoe(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 16, "processing hoe check stack");
	const int api = 1;
	const int village_id = 2;
	const int village = 3;
	const int stock = lua_istable(L, 4) ? 4 : 0;
	const int locks = lua_istable(L, 5) ? 5 : 0;
	if (stock) {
		for (std::size_t index = 1, count = lua_objlen(L, stock); index <= count;
				++index) {
			if (locks) {
				lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
				const bool locked = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (locked)
					continue;
			}
			lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
			const bool has_hoe = itemIsHoe(L, api, -1);
			lua_pop(L, 1);
			if (has_hoe) {
				lua_pushboolean(L, true);
				return 1;
			}
		}
	}
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = lua_gettop(L);
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int job = lua_gettop(L);
			lua_getfield(L, job, "actor");
			const bool actor_matches = lua_equal(L, -1, setup_actor);
			lua_pop(L, 1);
			lua_getfield(L, job, "kind");
			const std::string kind =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
			lua_pop(L, 1);
			if (actor_matches && (kind == "process" || kind == "fetch_tool")) {
				lua_getfield(L, job, kind == "process" ? "output" : "tool");
				const bool has_hoe = itemIsHoe(L, api, -1);
				lua_pop(L, 1);
				if (has_hoe) {
					lua_settop(L, setup_actor - 1);
					lua_pushboolean(L, true);
					return 1;
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents)) {
			const int resident_id = lua_gettop(L) - 1;
			const int resident = lua_gettop(L);
			if (lua_istable(L, resident) &&
					residentHasHoe(L, api, village_id, resident_id, resident)) {
				lua_settop(L, setup_actor - 1);
				lua_pushboolean(L, true);
				return 1;
			}
			lua_pop(L, 1);
		}
	}
	lua_settop(L, setup_actor - 1);
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_processing_store_targets(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	luaL_checkstack(L, 8, "processing target persistence stack");
	const int old_targets = 2;
	const int new_targets = 3;
	bool changed = false;
	lua_pushnil(L);
	while (lua_next(L, old_targets)) {
		lua_pushvalue(L, -2);
		lua_gettable(L, new_targets);
		const bool same = lua_rawequal(L, -1, -2) != 0;
		lua_pop(L, 1);
		if (!same)
			changed = true;
		lua_pop(L, 1);
		if (changed) {
			lua_pop(L, 1);
			break;
		}
	}
	if (!changed) {
		lua_pushnil(L);
		while (lua_next(L, new_targets)) {
			lua_pushvalue(L, -2);
			lua_gettable(L, old_targets);
			const bool same = lua_rawequal(L, -1, -2) != 0;
			lua_pop(L, 1);
			if (!same)
				changed = true;
			lua_pop(L, 1);
			if (changed) {
				lua_pop(L, 1);
				break;
			}
		}
	}
	if (!changed) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, true);
		return 2;
	}
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_getfield(L, -1, "native_village_store_set_village_fields");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, new_targets);
	lua_setfield(L, -2, "job_stock_targets");
	lua_call(L, 2, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, true);
	lua_pushboolean(L, saved);
	return 2;
}

namespace
{
bool builderHasMaterial(lua_State *L, int api, int village, int village_id, int job)
{
	lua_getfield(L, api, "build_material_available");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pop(L, 1);
	lua_getfield(L, village, "residents");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int residents = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, residents)) {
		const int resident_id = lua_gettop(L) - 1;
		bool matches = true;
		for (const char *field : {"resident", "assigned_resident"}) {
			lua_getfield(L, job, field);
			const bool assigned = lua_toboolean(L, -1) != 0;
			const bool same = !assigned || lua_equal(L, -1, resident_id);
			lua_pop(L, 1);
			if (!same) {
				matches = false;
				break;
			}
		}
		if (matches) {
			lua_getfield(L, api, "build_material_available");
			lua_pushvalue(L, job);
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, resident_id);
			lua_call(L, 3, 1);
			const bool available = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (available) {
				lua_pop(L, 3);
				return true;
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return false;
}

bool itemName(lua_State *L, int value, IItemDefManager *itemdef, std::string *name)
{
	if (lua_type(L, value) != LUA_TSTRING)
		return false;
	ItemStack stack;
	try {
		stack.deSerialize(lua_tostring(L, value), itemdef);
	} catch (const SerializationError &) {
		return false;
	}
	if (stack.empty())
		return false;
	*name = stack.name;
	return true;
}

void callPrerequisiteApi(lua_State *L, int api, const char *name, int village_id,
		int build_id, int producer_id)
{
	lua_getfield(L, api, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, build_id);
	lua_pushvalue(L, producer_id);
	lua_call(L, 3, 1);
	lua_pop(L, 1);
}
} // namespace

int ModApiFmMob::l_native_mob_builder_has_material(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			!lua_istable(L, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checkstack(L, 16, "builder material check stack");
	const bool available = builderHasMaterial(L, 1, 2, 3, 4);
	lua_pushboolean(L, available);
	return 1;
}

int ModApiFmMob::l_native_mob_link_material_producers(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			!lua_istable(L, 4))
		return 0;
	luaL_checkstack(L, 32, "material prerequisite planning stack");
	const int api = 1;
	const int village = 2;
	const int village_id = 3;
	const int bills = 4;
	lua_getfield(L, api, "link_existing_job_prerequisite");
	const bool can_link = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!can_link)
		return 0;
	lua_getfield(L, village, "setup_actor");
	const int setup_actor = lua_gettop(L);
	lua_getfield(L, village, "jobs");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	const int jobs = lua_gettop(L);
	auto *gamedef = getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	for (std::size_t bill_index = 1, bill_count = lua_objlen(L, bills);
			bill_index <= bill_count; ++bill_index) {
		lua_rawgeti(L, bills, static_cast<lua_Integer>(bill_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int bill = lua_gettop(L);
		lua_getfield(L, bill, "actor");
		const bool bill_actor_matches = lua_equal(L, -1, setup_actor);
		lua_pop(L, 1);
		if (!bill_actor_matches) {
			lua_pop(L, 1);
			continue;
		}
		lua_pushnil(L);
		while (lua_next(L, bill)) {
			const int iteration_top = lua_gettop(L);
			if (lua_type(L, -2) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -2)) != "actor" &&
					std::string_view(lua_tostring(L, -2)) != "project") {
				const std::string output(lua_tostring(L, -2));
				for (std::size_t producer_index = 1, job_count = lua_objlen(L, jobs);
						producer_index <= job_count; ++producer_index) {
					lua_rawgeti(L, jobs, static_cast<lua_Integer>(producer_index));
					if (!lua_istable(L, -1)) {
						lua_pop(L, 1);
						continue;
					}
					const int producer = lua_gettop(L);
					lua_getfield(L, producer, "kind");
					const std::string kind =
							lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
					lua_pop(L, 1);
					if (kind != "process" && kind != "cook") {
						lua_pop(L, 1);
						continue;
					}
					lua_getfield(L, producer, "actor");
					const bool producer_actor_matches = lua_equal(L, -1, setup_actor);
					lua_pop(L, 1);
					lua_getfield(L, producer, "output");
					std::string produced;
					const bool has_output = itemName(L, -1, itemdef, &produced);
					lua_pop(L, 1);
					if (!producer_actor_matches || !has_output || produced != output) {
						lua_pop(L, 1);
						continue;
					}
					const int producer_id = producer;
					lua_getfield(L, producer_id, "id");
					const int producer_job_id = lua_gettop(L);
					for (std::size_t build_index = 1, job_count = lua_objlen(L, jobs);
							build_index <= job_count; ++build_index) {
						lua_rawgeti(L, jobs, static_cast<lua_Integer>(build_index));
						if (!lua_istable(L, -1)) {
							lua_pop(L, 1);
							continue;
						}
						const int build = lua_gettop(L);
						lua_getfield(L, build, "kind");
						const bool is_build =
								lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "build";
						lua_pop(L, 1);
						lua_getfield(L, build, "item");
						const bool item_matches =
								lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == output;
						lua_pop(L, 1);
						lua_getfield(L, build, "actor");
						const bool build_actor_matches = lua_equal(L, -1, setup_actor);
						lua_pop(L, 1);
						lua_getfield(L, build, "build_item");
						const bool has_build_item = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (is_build && item_matches && build_actor_matches &&
								!has_build_item) {
							const int build_id = build;
							lua_getfield(L, build_id, "id");
							const int build_job_id = lua_gettop(L);
							const bool carries_material = builderHasMaterial(
									L, api, village, village_id, build_id);
							bool stocked = false;
							lua_getfield(L, api, "find_unreserved_stockpile_slot");
							if (lua_isfunction(L, -1)) {
								lua_pushvalue(L, village_id);
								lua_pushvalue(L, setup_actor);
								lua_pushlstring(L, output.data(), output.size());
								lua_call(L, 3, 1);
								stocked = lua_toboolean(L, -1) != 0;
								lua_pop(L, 1);
							} else {
								lua_pop(L, 1);
							}
							if (carries_material || stocked)
								callPrerequisiteApi(L, api,
										"unlink_existing_job_prerequisite", village_id,
										build_job_id, producer_job_id);
							else
								callPrerequisiteApi(L, api,
										"link_existing_job_prerequisite", village_id,
										build_job_id, producer_job_id);
							lua_pop(L, 1); // Build job id.
						}
						lua_settop(L, producer_job_id - 1);
					}
					lua_settop(L, producer - 1);
				}
			}
			lua_settop(L, iteration_top);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	return 0;
}
