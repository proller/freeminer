// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "exceptions.h"
#include "inventory.h"
#include "itemdef.h"

namespace
{
int loadJobs(lua_State *L, int api, int village_id)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_jobs");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_createtable(L, 8, 0);
		for (const char *field : {"kind", "actor", "output", "inputs", "input",
					 "input_count", "item", "id"}) {
			lua_pushstring(L, field);
			lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
		}
		lua_call(L, 2, 1);
		if (lua_istable(L, -1))
			return lua_gettop(L);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, api, "_load");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushvalue(L, village_id);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_getfield(L, -1, "jobs");
	lua_remove(L, -2);
	if (lua_istable(L, -1))
		return lua_gettop(L);
	lua_pop(L, 1);
	return 0;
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

lua_Number processingInputCount(lua_State *L, int job, const std::string &name)
{
	lua_getfield(L, job, "inputs");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, name.c_str());
		if (lua_isnumber(L, -1)) {
			const lua_Number count = lua_tonumber(L, -1);
			lua_pop(L, 2);
			return count;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_getfield(L, job, "input");
	const bool matches = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == name;
	lua_pop(L, 1);
	if (!matches)
		return 0;
	lua_getfield(L, job, "input_count");
	const lua_Number count = lua_isnil(L, -1) || !lua_toboolean(L, -1) ? 1
							 : lua_isnumber(L, -1) ? lua_tonumber(L, -1)
												   : 0;
	lua_pop(L, 1);
	return count;
}

std::optional<int> findProcessId(lua_State *L, int api, int village_id,
		const std::string &actor, const std::string &tree, const std::string &plank)
{
	const int jobs = loadJobs(L, api, village_id);
	if (!jobs)
		return std::nullopt;
	auto *gamedef = ModApiFmMob::getGameDef(L);
	IItemDefManager *itemdef = gamedef->idef();
	std::optional<int> result;
	for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "kind");
		const bool process = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == "process";
		lua_pop(L, 1);
		lua_getfield(L, job, "actor");
		const bool actor_matches = lua_type(L, -1) == LUA_TSTRING &&
								   std::string_view(lua_tostring(L, -1)) == actor;
		lua_pop(L, 1);
		lua_getfield(L, job, "output");
		std::string output;
		const bool output_matches = itemName(L, -1, itemdef, &output) && output == plank;
		lua_pop(L, 1);
		const lua_Number input_count = processingInputCount(L, job, tree);
		if (process && actor_matches && output_matches && input_count > 0) {
			lua_getfield(L, job, "id");
			if (!lua_isnil(L, -1))
				result = luaL_ref(L, LUA_REGISTRYINDEX);
			else
				lua_pop(L, 1);
			lua_pop(L, 1);
			if (result)
				break;
			continue;
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return result;
}

void linkJobs(lua_State *L, int api, const char *method, int village_id, int parent_ref,
		int child_ref)
{
	lua_getfield(L, api, method);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushvalue(L, village_id);
	lua_rawgeti(L, LUA_REGISTRYINDEX, parent_ref);
	lua_rawgeti(L, LUA_REGISTRYINDEX, child_ref);
	lua_call(L, 3, 0);
}
} // namespace

int ModApiFmMob::l_native_mob_lumber_stockpile_counts(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	IItemDefManager *itemdef = getGameDef(L)->idef();
	lua_Integer axes = 0;
	lua_Integer wood = 0;
	lua_Integer sticks = 0;
	for (std::size_t index = 1, count = lua_objlen(L, 1); index <= count; ++index) {
		lua_rawgeti(L, 1, static_cast<lua_Integer>(index));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			continue;
		}
		ItemStack stack;
		try {
			stack.deSerialize(lua_tostring(L, -1), itemdef);
		} catch (const SerializationError &) {
			lua_pop(L, 1);
			continue;
		}
		lua_pop(L, 1);
		if (stack.empty())
			continue;
		if (stack.name == "default:axe_wood")
			axes += stack.count;
		lua_rawgeti(L, 2, static_cast<lua_Integer>(index));
		const bool locked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (locked)
			continue;
		if (stack.name == "default:wood")
			wood += stack.count;
		else if (stack.name == "default:stick")
			sticks += stack.count;
	}
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, axes);
	lua_setfield(L, -2, "axes");
	lua_pushinteger(L, wood);
	lua_setfield(L, -2, "wood");
	lua_pushinteger(L, sticks);
	lua_setfield(L, -2, "sticks");
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_bootstrap(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
			lua_type(L, 4) != LUA_TSTRING || !lua_istable(L, 5) || !lua_istable(L, 9)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_getfield(L, 2, "stockpile_start");
	const bool stockpile_start = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, 2, "lumber_tool_bootstrap");
	const bool already_bootstrapped = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stockpile_start || already_bootstrapped || !lua_isnil(L, 7) ||
			!lua_isnil(L, 8)) {
		lua_createtable(L, 0, 0);
		return 1;
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_createtable(L, 0, 0);
		return 1;
	}
	lua_getfield(L, -1, "default:axe_wood");
	const bool axe_registered = !lua_isnil(L, -1);
	lua_pop(L, 2);
	if (!axe_registered) {
		lua_createtable(L, 0, 0);
		return 1;
	}

	const auto set_bootstrap_flag = [&]() {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_set_village_fields");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_pushvalue(L, 3);
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "lumber_tool_bootstrap");
		if (lua_pcall(L, 2, 1, 0) != 0) {
			lua_pop(L, 1);
			return false;
		}
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return saved;
	};
	const auto log_event = [&](const char *source) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		lua_pushliteral(L, "action");
		lua_pushliteral(L, "[fm_villagers] event=lumber_tool_bootstrap village=");
		lua_pushvalue(L, 3);
		lua_pushliteral(L, " source=");
		lua_pushstring(L, source);
		lua_concat(L, 4);
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	};

	lua_Integer axe_count = lua_isnumber(L, 6) ? lua_tointeger(L, 6) : 0;
	bool provisioned = false;
	if (axe_count == 0) {
		lua_getfield(L, 2, "stockpile");
		const int stockpile = lua_gettop(L);
		if (!lua_isnil(L, stockpile)) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "get_meta");
			lua_remove(L, -2);
			lua_pushvalue(L, stockpile);
			if (lua_pcall(L, 1, 1, 0) == 0 && !lua_isnil(L, -1)) {
				const int meta = lua_gettop(L);
				lua_getfield(L, meta, "get_inventory");
				lua_pushvalue(L, meta);
				if (lua_pcall(L, 1, 1, 0) == 0 && !lua_isnil(L, -1)) {
					const int inventory = lua_gettop(L);
					lua_getglobal(L, "ItemStack");
					lua_pushliteral(L, "default:axe_wood");
					if (lua_pcall(L, 1, 1, 0) == 0) {
						const int item = lua_gettop(L);
						lua_getfield(L, inventory, "add_item");
						lua_pushvalue(L, inventory);
						lua_pushliteral(L, "main");
						lua_pushvalue(L, item);
						if (lua_pcall(L, 3, 1, 0) == 0) {
							const int leftover = lua_gettop(L);
							lua_getfield(L, leftover, "is_empty");
							lua_pushvalue(L, leftover);
							if (lua_pcall(L, 1, 1, 0) == 0) {
								provisioned = lua_toboolean(L, -1) != 0;
								lua_pop(L, 1);
							}
						}
					}
				}
			}
			lua_settop(L, base);
		}
	}
	if (provisioned)
		axe_count = 1;
	if (axe_count > 0) {
		if (set_bootstrap_flag())
			log_event(provisioned ? "migration" : "stockpile");
		lua_createtable(L, 0, 0);
		return 1;
	}
	lua_getfield(L, 2, "stockpile");
	const bool has_stockpile = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!has_stockpile) {
		lua_createtable(L, 0, 0);
		return 1;
	}

	lua_rawgeti(L, 9, 1);
	const int resident = lua_gettop(L);
	if (lua_isnil(L, resident)) {
		static std::unordered_map<std::string, lua_Number> next_log;
		const std::string village_id(lua_tostring(L, 3));
		lua_Number now = 0;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_gametime");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1) && lua_pcall(L, 0, 1, 0) == 0 && lua_isnumber(L, -1))
			now = lua_tonumber(L, -1);
		lua_settop(L, base);
		if (now >= next_log[village_id]) {
			next_log[village_id] = now + 60;
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "log");
			lua_remove(L, -2);
			if (lua_isfunction(L, -1)) {
				lua_pushliteral(L, "action");
				lua_pushliteral(
						L, "[fm_villagers] event=lumber_tool_bootstrap_wait village=");
				lua_pushvalue(L, 3);
				lua_pushliteral(L, " reason=stockpile_full_no_idle_resident");
				lua_concat(L, 3);
				if (lua_pcall(L, 2, 0, 0) != 0)
					lua_pop(L, 1);
			}
		}
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "wait");
		return 1;
	}

	lua_getfield(L, 2, "residents");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_createtable(L, 0, 0);
		return 1;
	}
	lua_pushvalue(L, resident);
	lua_gettable(L, -2);
	const int resident_data = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_append_job");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_createtable(L, 0, 0);
		return 1;
	}
	lua_pushvalue(L, 3);
	lua_createtable(L, 0, 8);
	const int job = lua_gettop(L);
	lua_pushliteral(L, "fetch_tool");
	lua_setfield(L, job, "kind");
	lua_getfield(L, 2, "stockpile");
	lua_setfield(L, job, "target");
	lua_pushinteger(L, 70);
	lua_setfield(L, job, "priority");
	lua_getfield(L, resident_data, "role");
	lua_setfield(L, job, "role");
	lua_pushvalue(L, resident);
	lua_setfield(L, job, "resident");
	lua_pushvalue(L, 4);
	lua_setfield(L, job, "actor");
	lua_pushliteral(L, "default:axe_wood");
	lua_setfield(L, job, "tool");
	lua_pushboolean(L, true);
	lua_setfield(L, job, "bootstrap");
	lua_pushnumber(L, 1.9);
	lua_setfield(L, job, "reach");
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_settop(L, base);
		lua_createtable(L, 0, 0);
		return 1;
	}
	const int job_id = lua_gettop(L);
	if (lua_isnil(L, job_id)) {
		lua_settop(L, base);
		lua_createtable(L, 0, 0);
		return 1;
	}
	set_bootstrap_flag();
	log_event("starter_job");
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, job_id);
	lua_setfield(L, -2, "fetch_id");
	lua_pushvalue(L, resident);
	lua_setfield(L, -2, "fetch_resident");
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_stock_targets(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TNUMBER ||
			!std::isfinite(lua_tonumber(L, 2)) || lua_tonumber(L, 2) < 0) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number residents = std::floor(lua_tonumber(L, 2));
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int registered = lua_gettop(L);
	lua_createtable(L, 0, 3);
	const int targets = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, 1)) {
		lua_pushvalue(L, -2);
		lua_pushvalue(L, -2);
		lua_settable(L, targets);
		lua_pop(L, 1);
	}
	bool changed = false;
	struct Target
	{
		const char *name;
		lua_Number count;
	};
	for (const Target &entry : {Target{"default:wood", 3}, Target{"default:stick", 2},
				 Target{"default:axe_wood", 1}}) {
		lua_getfield(L, registered, entry.name);
		const bool exists = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (!exists)
			continue;
		lua_getfield(L, targets, entry.name);
		const bool has_current = lua_istable(L, -1);
		const int current = has_current ? lua_gettop(L) : 0;
		if (has_current)
			lua_getfield(L, current, "base");
		else
			lua_pushnumber(L, 0);
		const lua_Number base = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		if (has_current)
			lua_getfield(L, current, "per_resident");
		else
			lua_pushnumber(L, 0);
		const lua_Number per_resident = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		if (base + per_resident * residents < entry.count) {
			lua_createtable(L, 0, 2);
			const int replacement = lua_gettop(L);
			lua_pushnumber(
					L, std::max(base, std::ceil(entry.count - per_resident * residents)));
			lua_setfield(L, replacement, "base");
			lua_pushnumber(L, per_resident);
			lua_setfield(L, replacement, "per_resident");
			lua_setfield(L, targets, entry.name);
			changed = true;
		}
		lua_pop(L, 1);
	}
	if (!changed) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, targets);
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_continue(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5)) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checkstack(L, 48, "lumber planner continuation stack");
	const int api = 1;
	const int village = 2;
	const int gather = 3;
	const int scan = 4;
	const int selected = 5;
	const int base = lua_gettop(L);
	const auto callApi = [L, api](const char *name, int arguments, int results) {
		lua_getfield(L, api, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, arguments + 1);
			return false;
		}
		lua_insert(L, lua_gettop(L) - arguments);
		lua_call(L, arguments, results);
		return true;
	};
	const auto setStateFromSelected = [L, selected](int state, const char *name) {
		lua_getfield(L, selected, name);
		lua_setfield(L, state, name);
	};

	lua_getfield(L, village, "id");
	const int village_id = lua_gettop(L);
	lua_getfield(L, village, "setup_actor");
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int actor = lua_gettop(L);
	lua_getfield(L, gather, "id");
	const int gather_id = lua_gettop(L);
	lua_getfield(L, scan, "can_work");
	const bool can_work = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, scan, "best_time");
	const bool have_resident_best_time = lua_isnumber(L, -1);
	const lua_Number resident_best_time =
			have_resident_best_time ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, scan, "resident_count");
	const lua_Integer residents = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	lua_getfield(L, scan, "free");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int free_residents = lua_gettop(L);
	lua_newtable(L);
	const int state = lua_gettop(L);
	for (const char *field : {"process_id", "fetch_id", "fetch_resident", "fetch_tool",
				 "desired_axe", "upgrade_in_stock"})
		setStateFromSelected(state, field);

	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	if (!callApi("get_stockpile", 2, 1))
		lua_pushnil(L);
	const int stock = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	if (!callApi("get_stockpile_slot_locks", 2, 1))
		lua_pushnil(L);
	const int locks = lua_gettop(L);
	lua_newtable(L);
	const int empty_locks = lua_gettop(L);
	const int valid_locks = lua_istable(L, locks) ? locks : empty_locks;
	if (lua_istable(L, stock)) {
		lua_pushcfunction(L, l_native_mob_lumber_stockpile_counts);
		lua_pushvalue(L, stock);
		lua_pushvalue(L, valid_locks);
		lua_call(L, 2, 1);
	} else {
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "axes");
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "wood");
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "sticks");
	}
	const int counts = lua_gettop(L);
	int stock_axe = 0;
	int stock_axe_time = 0;
	if (lua_istable(L, stock) && lua_istable(L, locks)) {
		lua_pushcfunction(L, l_native_mob_best_stockpile_axe);
		lua_pushvalue(L, stock);
		lua_pushvalue(L, locks);
		lua_call(L, 2, 2);
		stock_axe = lua_gettop(L) - 1;
		stock_axe_time = lua_gettop(L);
	} else {
		lua_pushnil(L);
		stock_axe = lua_gettop(L);
		lua_pushnil(L);
		stock_axe_time = lua_gettop(L);
	}
	const bool stock_axe_useful =
			lua_type(L, stock_axe) == LUA_TSTRING &&
			(!have_resident_best_time ||
					(lua_isnumber(L, stock_axe_time) &&
							lua_tonumber(L, stock_axe_time) < resident_best_time));
	lua_getfield(L, state, "process_id");
	const bool has_process = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, state, "fetch_id");
	const bool has_fetch = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, state, "upgrade_in_stock");
	const bool upgrade_in_stock = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (can_work && !has_process && !has_fetch && !upgrade_in_stock &&
			!stock_axe_useful) {
		lua_pushnil(L);
		return 1;
	}

	if (lua_istable(L, stock)) {
		lua_pushcfunction(L, l_native_mob_lumber_bootstrap);
		lua_pushvalue(L, api);
		lua_pushvalue(L, village);
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_pushvalue(L, stock);
		lua_getfield(L, counts, "axes");
		lua_getfield(L, state, "process_id");
		lua_getfield(L, state, "fetch_id");
		lua_pushvalue(L, free_residents);
		lua_call(L, 9, 1);
		if (lua_istable(L, -1)) {
			const int bootstrap = lua_gettop(L);
			lua_getfield(L, bootstrap, "wait");
			const bool wait = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (wait) {
				lua_pushnil(L);
				return 1;
			}
			lua_getfield(L, bootstrap, "fetch_id");
			if (!lua_isnil(L, -1))
				lua_setfield(L, state, "fetch_id");
			else
				lua_pop(L, 1);
			lua_getfield(L, bootstrap, "fetch_resident");
			if (!lua_isnil(L, -1))
				lua_setfield(L, state, "fetch_resident");
			else
				lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, state, "fetch_id");
	const bool has_fetch_after_bootstrap = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_rawgeti(L, free_residents, 1);
	const int first_free = lua_gettop(L);
	if (!has_fetch_after_bootstrap && stock_axe_useful && lua_toboolean(L, first_free)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, first_free);
		lua_pushvalue(L, actor);
		lua_pushvalue(L, stock_axe);
		const bool queue_call_ok = callApi("queue_tool_pickup", 4, 1);
		if (queue_call_ok && lua_toboolean(L, -1)) {
			lua_setfield(L, state, "fetch_id");
			lua_pushvalue(L, first_free);
			lua_setfield(L, state, "fetch_resident");
		} else if (queue_call_ok) {
			lua_pop(L, 1);
		}
	}

	lua_getfield(L, state, "process_id");
	const bool has_process_after_bootstrap = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, state, "fetch_id");
	const bool has_fetch_after_pickup = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, state, "desired_axe");
	const bool has_desired_axe = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!has_process_after_bootstrap && !has_fetch_after_pickup && !has_desired_axe) {
		lua_getfield(L, counts, "wood");
		const lua_Integer wood = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
		lua_getfield(L, counts, "sticks");
		const lua_Integer sticks = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
		lua_pop(L, 1);
		if (wood >= 3 && sticks >= 2) {
			lua_createtable(L, 0, 2);
			lua_pushinteger(L, 3);
			lua_setfield(L, -2, "default:wood");
			lua_pushinteger(L, 2);
			lua_setfield(L, -2, "default:stick");
			lua_pushliteral(L, "default:axe_wood");
			lua_pushinteger(L, 1);
			const bool find_recipe_ok = callApi("find_processing_recipe", 3, 1);
			if (find_recipe_ok && !lua_isnil(L, -1)) {
				const int recipe = lua_gettop(L);
				lua_pushvalue(L, village_id);
				lua_pushvalue(L, actor);
				lua_pushvalue(L, recipe);
				const bool queue_processing_ok = callApi("queue_processing", 3, 1);
				if (queue_processing_ok && !lua_isnil(L, -1))
					lua_setfield(L, state, "process_id");
				else if (queue_processing_ok)
					lua_pop(L, 1);
				lua_pop(L, 1); // Recipe.
			} else if (find_recipe_ok) {
				lua_pop(L, 1);
			}
		}
	}

	lua_getfield(L, village, "stock_targets");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	lua_pushinteger(L, residents);
	lua_pushcfunction(L, l_native_mob_lumber_stock_targets);
	lua_insert(L, -3);
	lua_call(L, 2, 1);
	if (lua_istable(L, -1)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, -2);
		if (callApi("set_stock_targets", 2, 0)) {
			// The planner owns the target update; no Lua result is needed.
		}
	}
	lua_pop(L, 1);

	lua_pushcfunction(L, l_native_mob_lumber_tool_chain_step);
	lua_pushvalue(L, api);
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, actor);
	lua_pushvalue(L, gather_id);
	for (const char *field : {"process_id", "fetch_id", "fetch_resident", "fetch_tool",
				 "desired_axe", "upgrade_in_stock"})
		lua_getfield(L, state, field);
	lua_pushvalue(L, free_residents);
	lua_pushboolean(L, can_work);
	lua_call(L, 12, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_worker_scan(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			!lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const int api = 1;
	const int village_id = 2;
	const int gather = 3;
	if (!lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const int residents = 4;
	std::vector<std::string> resident_ids;
	lua_pushnil(L);
	while (lua_next(L, residents)) {
		if (lua_type(L, -2) == LUA_TSTRING)
			resident_ids.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
	std::sort(resident_ids.begin(), resident_ids.end());
	lua_getfield(L, gather, "id");
	const int gather_id = lua_gettop(L);
	bool can_work = false;
	bool gather_in_progress = false;
	lua_Number resident_best_time = 0;
	bool have_best_time = false;
	lua_newtable(L);
	const int free = lua_gettop(L);
	lua_Integer free_count = 0;
	auto pushApiCall = [L, api](const char *method, int arguments, int results) {
		lua_getfield(L, api, method);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, arguments + 1);
			return false;
		}
		lua_insert(L, lua_gettop(L) - arguments);
		lua_call(L, arguments, results);
		return true;
	};
	for (const std::string &resident_id : resident_ids) {
		lua_getfield(L, residents, resident_id.c_str());
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int resident = lua_gettop(L);
		lua_pushvalue(L, village_id);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		if (!pushApiCall("get_active_resident", 2, 1))
			lua_pushnil(L);
		const int object = lua_gettop(L);
		lua_pushvalue(L, village_id);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		if (!pushApiCall("get_resident_job", 2, 1))
			lua_pushnil(L);
		const int busy_job = lua_gettop(L);
		lua_pushvalue(L, village_id);
		lua_pushlstring(L, resident_id.data(), resident_id.size());
		if (!pushApiCall("is_resident_busy", 2, 1))
			lua_pushboolean(L, false);
		const bool busy = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		bool owns_gather = false;
		if (lua_istable(L, busy_job)) {
			lua_getfield(L, busy_job, "id");
			owns_gather = !lua_isnil(L, -1) && lua_equal(L, -1, gather_id);
			lua_pop(L, 1);
		}
		if (owns_gather)
			gather_in_progress = true;
		lua_getfield(L, resident, "transfer");
		const bool transferring = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, resident, "carried");
		const bool carried_empty =
				lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) ||
				(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
		lua_pop(L, 1);
		const bool available = !lua_isnil(L, object) && !lua_isboolean(L, object) &&
							   !transferring && carried_empty && (!busy || owns_gather);
		if (available) {
			lua_getfield(L, api, "worker_dig_tool");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, gather);
				lua_pushvalue(L, object);
				lua_pushvalue(L, village_id);
				lua_pushlstring(L, resident_id.data(), resident_id.size());
				lua_call(L, 4, 1);
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "available");
					const bool has_tool = lua_toboolean(L, -1) != 0;
					lua_pop(L, 1);
					lua_getfield(L, -1, "time");
					if (has_tool && lua_isnumber(L, -1) &&
							std::isfinite(lua_tonumber(L, -1))) {
						const lua_Number time = lua_tonumber(L, -1);
						can_work = true;
						if (!have_best_time || time < resident_best_time) {
							resident_best_time = time;
							have_best_time = true;
						}
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
			if (!busy) {
				lua_getfield(L, object, "get_wielded_item");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, object);
					lua_call(L, 1, 1);
					const int wielded = lua_gettop(L);
					lua_getfield(L, wielded, "is_empty");
					if (lua_isfunction(L, -1)) {
						lua_pushvalue(L, wielded);
						lua_call(L, 1, 1);
						if (lua_toboolean(L, -1)) {
							lua_pushlstring(L, resident_id.data(), resident_id.size());
							lua_rawseti(L, free, ++free_count);
						} else {
							lua_pop(L, 1);
						}
					} else {
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
			}
		}
		lua_pop(L, 3);
	}
	lua_createtable(L, 0, 5);
	lua_pushboolean(L, can_work);
	lua_setfield(L, -2, "can_work");
	lua_pushboolean(L, gather_in_progress);
	lua_setfield(L, -2, "gather_in_progress");
	lua_pushvalue(L, free);
	lua_setfield(L, -2, "free");
	lua_pushinteger(L, static_cast<lua_Integer>(resident_ids.size()));
	lua_setfield(L, -2, "resident_count");
	if (have_best_time)
		lua_pushnumber(L, resident_best_time);
	else
		lua_pushnil(L);
	lua_setfield(L, -2, "best_time");
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_job_selection(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || !lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const int api = 1;
	lua_getfield(L, api, "next_axe_upgrade");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 2);
		lua_call(L, 1, 1);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	const int desired = lua_gettop(L);
	const bool has_desired = lua_toboolean(L, desired) != 0;
	std::string target = "default:axe_wood";
	if (has_desired) {
		if (lua_type(L, desired) != LUA_TSTRING)
			target.clear();
		else
			target = lua_tostring(L, desired);
	}
	IItemDefManager *itemdef = getGameDef(L)->idef();
	lua_createtable(L, 0, 5);
	const int result = lua_gettop(L);
	if (!lua_isnil(L, desired)) {
		lua_pushvalue(L, desired);
		lua_setfield(L, result, "desired_axe");
	}
	for (std::size_t index = 1, count = lua_objlen(L, 4); index <= count; ++index) {
		lua_rawgeti(L, 4, static_cast<lua_Integer>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "kind");
		const bool process = lua_type(L, -1) == LUA_TSTRING &&
							 std::string_view(lua_tostring(L, -1)) == "process";
		const bool fetch = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "fetch_tool";
		lua_pop(L, 1);
		if (process) {
			lua_getfield(L, job, "output");
			std::string output;
			const bool matches = itemName(L, -1, itemdef, &output) && !target.empty() &&
								 output == target;
			lua_pop(L, 1);
			lua_getfield(L, result, "process_id");
			const bool already_selected = !lua_isnil(L, -1);
			lua_pop(L, 1);
			if (matches && !already_selected) {
				lua_getfield(L, job, "id");
				if (!lua_isnil(L, -1))
					lua_setfield(L, result, "process_id");
				else
					lua_pop(L, 1);
			}
		} else if (fetch && !target.empty()) {
			lua_getfield(L, job, "tool");
			const bool matches = lua_type(L, -1) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, -1)) == target;
			lua_pop(L, 1);
			if (matches) {
				for (const auto &field :
						{std::pair<const char *, const char *>{"id", "fetch_id"},
								{"resident", "fetch_resident"}, {"tool", "fetch_tool"}}) {
					lua_getfield(L, job, field.first);
					lua_setfield(L, result, field.second);
				}
			}
		}
		lua_pop(L, 1);
	}
	if (has_desired) {
		lua_getfield(L, api, "find_unreserved_stockpile_slot");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, 2);
			lua_pushvalue(L, 3);
			lua_pushvalue(L, desired);
			lua_call(L, 3, 1);
			lua_setfield(L, result, "upgrade_in_stock");
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushvalue(L, result);
	return 1;
}

int ModApiFmMob::l_native_mob_lumber_tool_chain_step(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || !lua_istable(L, 11)) {
		lua_pushnil(L);
		return 1;
	}
	const int api = 1;
	const int village_id = 2;
	const int actor = 3;
	const int gather_id = 4;
	const int process_id = 5;
	const int fetch_id = 6;
	const int fetch_resident = 7;
	const int fetch_tool = 8;
	const int desired_axe = 9;
	const int upgrade_in_stock = 10;
	const int free_residents = 11;
	const bool can_work = lua_toboolean(L, 12) != 0;
	auto callApi = [L, api](const char *name, int arguments, int results) {
		lua_getfield(L, api, name);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, arguments + 1);
			return false;
		}
		lua_insert(L, lua_gettop(L) - arguments);
		lua_call(L, arguments, results);
		return true;
	};
	auto callCore = [L](const char *name, int arguments, int results) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, name);
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, arguments + 1);
			return false;
		}
		lua_insert(L, lua_gettop(L) - arguments);
		lua_call(L, arguments, results);
		return true;
	};
	if (can_work && !lua_toboolean(L, process_id) && !lua_toboolean(L, fetch_id) &&
			!lua_toboolean(L, upgrade_in_stock)) {
		lua_pushnil(L);
		return 1;
	}
	auto assignGatherResident = [&](int resident) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, gather_id);
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "harvest_phase");
		lua_rawseti(L, -2, 1);
		if (!callCore("native_village_store_job_fields", 3, 1))
			return;
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		lua_getfield(L, -1, "harvest_phase");
		const bool has_harvest_phase = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (has_harvest_phase)
			return;
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, gather_id);
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, resident);
		lua_setfield(L, -2, "resident");
		if (callCore("native_village_store_set_job_fields", 3, 1))
			lua_pop(L, 1);
	};
	auto link = [&](int parent, int child) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, parent);
		lua_pushvalue(L, child);
		if (callApi("link_existing_job_prerequisite", 3, 1))
			lua_pop(L, 1);
	};
	if (lua_toboolean(L, fetch_id)) {
		int resident = fetch_resident;
		if (!lua_toboolean(L, resident)) {
			lua_rawgeti(L, free_residents, 1);
			resident = lua_gettop(L);
		}
		if (lua_toboolean(L, resident)) {
			assignGatherResident(resident);
			if (lua_toboolean(L, process_id) && !lua_isnil(L, desired_axe) &&
					lua_equal(L, fetch_tool, desired_axe))
				link(fetch_id, process_id);
			link(gather_id, fetch_id);
		}
		if (resident != fetch_resident)
			lua_pop(L, 1);
		lua_pushvalue(L, fetch_id);
		return 1;
	}
	lua_rawgeti(L, free_residents, 1);
	const int first_free = lua_gettop(L);
	bool should_fetch =
			lua_toboolean(L, first_free) &&
			(lua_toboolean(L, process_id) || lua_toboolean(L, upgrade_in_stock));
	if (lua_toboolean(L, first_free) && !should_fetch && lua_isnil(L, desired_axe)) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, actor);
		lua_pushliteral(L, "default:axe_wood");
		if (callApi("find_unreserved_stockpile_slot", 3, 1)) {
			should_fetch = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
	}
	int new_fetch = 0;
	if (should_fetch) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, first_free);
		lua_pushvalue(L, actor);
		if (lua_isnil(L, desired_axe))
			lua_pushliteral(L, "default:axe_wood");
		else
			lua_pushvalue(L, desired_axe);
		if (callApi("queue_tool_pickup", 4, 1)) {
			new_fetch = lua_gettop(L);
			if (lua_toboolean(L, new_fetch)) {
				assignGatherResident(first_free);
				if (lua_toboolean(L, process_id))
					link(new_fetch, process_id);
				link(gather_id, new_fetch);
			}
		}
	}
	if (lua_toboolean(L, process_id))
		lua_pushvalue(L, process_id);
	else if (new_fetch)
		lua_pushvalue(L, new_fetch);
	else
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_connect_lumber_chain(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TTABLE || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING ||
			lua_type(L, 5) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	const int api = 1;
	const int village_id = 2;
	const int actor_index = 3;
	const std::string actor = lua_tostring(L, actor_index);
	const std::string tree = lua_tostring(L, 4);
	const std::string plank = lua_tostring(L, 5);
	const bool has_gather = !lua_isnoneornil(L, 6) && lua_toboolean(L, 6);
	int gather_ref = LUA_NOREF;
	if (has_gather) {
		lua_pushvalue(L, 6);
		gather_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	}

	auto process_id = findProcessId(L, api, village_id, actor, tree, plank);
	if (!process_id) {
		lua_getfield(L, api, "find_processing_recipe");
		if (lua_isfunction(L, -1)) {
			lua_pushlstring(L, tree.data(), tree.size());
			lua_pushlstring(L, plank.data(), plank.size());
			lua_pushinteger(L, 1);
			lua_call(L, 3, 1);
			if (!lua_isnil(L, -1)) {
				const int recipe = lua_gettop(L);
				lua_getfield(L, api, "queue_processing");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, village_id);
					lua_pushvalue(L, actor_index);
					lua_pushvalue(L, recipe);
					lua_call(L, 3, 1);
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
				lua_pop(L, 1); // recipe
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
		process_id = findProcessId(L, api, village_id, actor, tree, plank);
	}
	if (!process_id) {
		if (gather_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, gather_ref);
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	if (has_gather) {
		const auto jobs = loadJobs(L, api, village_id);
		lua_Number required_logs = 0;
		if (jobs) {
			for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
					++index) {
				lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				const int job = lua_gettop(L);
				lua_rawgeti(L, LUA_REGISTRYINDEX, *process_id);
				lua_getfield(L, job, "id");
				const bool process_matches = !lua_isnil(L, -1) && lua_equal(L, -1, -2);
				lua_pop(L, 2);
				if (process_matches) {
					required_logs = processingInputCount(L, job, tree);
					lua_pop(L, 1);
					break;
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		lua_getfield(L, api, "get_stockpile");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, actor_index);
			lua_call(L, 2, 1);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
		const int stock = lua_gettop(L);
		lua_getfield(L, api, "get_stockpile_slot_locks");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, village_id);
			lua_pushvalue(L, actor_index);
			lua_call(L, 2, 1);
		} else {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
		const int locks = lua_gettop(L);
		lua_Number available_logs = 0;
		if (lua_istable(L, stock) && lua_istable(L, locks)) {
			auto *gamedef = getGameDef(L);
			IItemDefManager *itemdef = gamedef->idef();
			for (std::size_t index = 1, count = lua_objlen(L, stock); index <= count;
					++index) {
				lua_rawgeti(L, locks, static_cast<lua_Integer>(index));
				const bool locked = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (locked)
					continue;
				lua_rawgeti(L, stock, static_cast<lua_Integer>(index));
				if (lua_type(L, -1) == LUA_TSTRING) {
					ItemStack stack;
					try {
						stack.deSerialize(lua_tostring(L, -1), itemdef);
					} catch (const SerializationError &) {
						stack.clear();
					}
					if (!stack.empty() && stack.name == tree)
						available_logs += stack.count;
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 2); // locks and stock
		if (available_logs >= required_logs) {
			linkJobs(L, api, "unlink_existing_job_prerequisite", village_id, *process_id,
					gather_ref);
		} else {
			linkJobs(L, api, "link_existing_job_prerequisite", village_id, *process_id,
					gather_ref);
		}
	}

	const auto jobs = loadJobs(L, api, village_id);
	if (jobs) {
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int job = lua_gettop(L);
			lua_getfield(L, job, "kind");
			const bool build = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "build";
			lua_pop(L, 1);
			lua_getfield(L, job, "actor");
			const bool actor_matches = lua_type(L, -1) == LUA_TSTRING &&
									   std::string_view(lua_tostring(L, -1)) == actor;
			lua_pop(L, 1);
			lua_getfield(L, job, "item");
			const bool item_matches = lua_type(L, -1) == LUA_TSTRING &&
									  std::string_view(lua_tostring(L, -1)) == plank;
			lua_pop(L, 1);
			if (build && actor_matches && item_matches) {
				lua_getfield(L, job, "id");
				if (!lua_isnil(L, -1)) {
					const int build_id = luaL_ref(L, LUA_REGISTRYINDEX);
					linkJobs(L, api, "link_existing_job_prerequisite", village_id,
							build_id, *process_id);
					luaL_unref(L, LUA_REGISTRYINDEX, build_id);
				} else {
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (gather_ref != LUA_NOREF)
		luaL_unref(L, LUA_REGISTRYINDEX, gather_ref);
	luaL_unref(L, LUA_REGISTRYINDEX, *process_id);
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}
