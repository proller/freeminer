// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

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

std::string value_string(lua_State *L, int index)
{
	std::size_t length = 0;
	const char *value = lua_tolstring(L, index, &length);
	return value ? std::string(value, length) : std::string();
}

void log_warning(lua_State *L, const std::string &message)
{
	if (!push_core_function(L, "log"))
		return;
	lua_pushliteral(L, "warning");
	lua_pushlstring(L, message.data(), message.size());
	if (lua_pcall(L, 2, 0, 0) != 0)
		lua_pop(L, 1);
}

bool push_resident_adapter(lua_State *L, int object, int data)
{
	if (!lua_istable(L, data))
		return false;
	lua_getfield(L, data, "village_id");
	const bool village_valid = valid_id(L, -1);
	const int village_id = lua_gettop(L);
	lua_getfield(L, data, "resident_id");
	const bool resident_valid = valid_id(L, -1);
	const int resident_id = lua_gettop(L);
	if (!village_valid || !resident_valid)
		return false;
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, object);
	lua_setfield(L, -2, "object");
	lua_pushvalue(L, village_id);
	lua_setfield(L, -2, "village_id");
	lua_pushvalue(L, resident_id);
	lua_setfield(L, -2, "resident_id");
	return true;
}

bool is_villager_species(lua_State *L, int index)
{
	return lua_type(L, index) == LUA_TSTRING &&
		   std::string_view(lua_tostring(L, index)) == "freeminer_villagers:villager";
}

bool push_string_array(lua_State *L, std::initializer_list<const char *> values)
{
	lua_createtable(L, static_cast<int>(values.size()), 0);
	int index = 1;
	for (const char *value : values) {
		lua_pushstring(L, value);
		lua_rawseti(L, -2, index++);
	}
	return true;
}

bool push_store_fields(
		lua_State *L, int village_id, std::initializer_list<const char *> fields)
{
	if (!push_core_function(L, "native_village_store_fields"))
		return false;
	lua_pushvalue(L, village_id);
	push_string_array(L, fields);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return lua_istable(L, -1);
}

bool push_store_resident(lua_State *L, int village_id, int resident_id)
{
	if (!push_core_function(L, "native_village_store_resident"))
		return false;
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	return lua_istable(L, -1);
}

bool persist_village_fields(lua_State *L, int village_id, int fields)
{
	if (!push_core_function(L, "native_village_store_set_village_fields"))
		return false;
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, fields);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return saved;
}

void copy_array(lua_State *L, int source);

bool append_resident_drop(
		lua_State *L, int drops, int resident_id, int position, int items)
{
	if (lua_isnil(L, drops)) {
		lua_pop(L, 1);
		lua_newtable(L);
		drops = lua_gettop(L);
	} else if (!lua_istable(L, drops)) {
		return false;
	}
	const int index = static_cast<int>(lua_objlen(L, drops) + 1);
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, resident_id);
	lua_setfield(L, -2, "resident");
	lua_createtable(L, 0, 3);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		lua_setfield(L, -2, axis);
	}
	lua_setfield(L, -2, "pos");
	copy_array(L, items);
	lua_setfield(L, -2, "items");
	lua_rawseti(L, drops, index);
	return true;
}

bool release_legacy_bed(lua_State *L, int beds, int resident_id, int resident)
{
	if (!lua_istable(L, beds))
		return true;
	lua_getfield(L, resident, "bed");
	const int resident_bed = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, beds) != 0) {
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "resident");
			bool assigned = lua_equal(L, -1, resident_id) != 0;
			lua_pop(L, 1);
			if (!assigned && lua_istable(L, resident_bed)) {
				lua_getfield(L, -1, "pos");
				const int bed_position = lua_gettop(L);
				if (lua_istable(L, bed_position)) {
					assigned = true;
					for (const char *axis : {"x", "y", "z"}) {
						lua_getfield(L, bed_position, axis);
						lua_getfield(L, resident_bed, axis);
						const bool equal = lua_type(L, -1) == LUA_TNUMBER &&
										   lua_type(L, -2) == LUA_TNUMBER &&
										   lua_tonumber(L, -1) == lua_tonumber(L, -2);
						lua_pop(L, 2);
						if (!equal)
							assigned = false;
					}
				}
				lua_pop(L, 1);
			}
			if (assigned) {
				lua_pushnil(L);
				lua_setfield(L, -2, "resident");
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return true;
}

bool resident_item_id(lua_State *L, int item)
{
	lua_getfield(L, item, "is_empty");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, item);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		return false;
	}
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return !empty;
}

void copy_array(lua_State *L, int source)
{
	const int target = lua_gettop(L) + 1;
	const std::size_t count = lua_objlen(L, source);
	lua_createtable(L, static_cast<int>(count), 0);
	for (std::size_t index = 1; index <= count; ++index) {
		lua_rawgeti(L, source, static_cast<int>(index));
		lua_rawseti(L, target, static_cast<int>(index));
	}
}

void drop_resident_inventory(lua_State *L, int object, int data, int api)
{
	if (!lua_istable(L, data) || !lua_istable(L, api))
		return;
	lua_getfield(L, data, "village_id");
	const int village_id = lua_gettop(L);
	lua_getfield(L, data, "resident_id");
	const int resident_id = lua_gettop(L);
	if (!valid_id(L, village_id) || !valid_id(L, resident_id))
		return;
	lua_getfield(L, api, "get_active_resident");
	if (!lua_isfunction(L, -1))
		return;
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_equal(L, -1, object))
		return;
	lua_pop(L, 1);
	if (!push_store_fields(L, village_id,
				{"beds", "death_drops", "jobs", "meeting", "residents", "setup_actor",
						"stockpile"}))
		return;
	const int village = lua_gettop(L);
	if (!push_store_resident(L, village_id, resident_id))
		return;
	const int resident = lua_gettop(L);
	lua_getfield(L, object, "get_pos");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, object);
		if (lua_pcall(L, 1, 1, 0) != 0)
			lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
		lua_pushnil(L);
	}
	int position = lua_gettop(L);
	if (!lua_istable(L, position)) {
		lua_pop(L, 1);
		lua_getfield(L, resident, "bed");
		position = lua_gettop(L);
	}
	if (!lua_istable(L, position)) {
		lua_pop(L, 1);
		lua_getfield(L, village, "stockpile");
		position = lua_gettop(L);
	}
	if (!lua_istable(L, position)) {
		lua_pop(L, 1);
		lua_getfield(L, village, "meeting");
		position = lua_gettop(L);
	}
	if (!lua_istable(L, position))
		return;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		lua_pop(L, 1);
		if (!valid)
			return;
	}
	lua_getfield(L, resident, "transfer");
	const bool transfer = lua_istable(L, -1);
	lua_pop(L, 1);
	if (transfer) {
		lua_getfield(L, api, "resolve_transfer");
		if (!lua_isfunction(L, -1))
			return;
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_getfield(L, resident, "transfer");
		if (lua_istable(L, -1))
			lua_getfield(L, -1, "actor");
		else
			lua_pushnil(L);
		lua_remove(L, -2);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_getfield(L, village, "setup_actor");
		}
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushliteral(L, "");
		}
		if (lua_pcall(L, 3, 0, 0) != 0) {
			lua_pop(L, 1);
			return;
		}
		if (!push_store_resident(L, village_id, resident_id))
			return;
		lua_replace(L, resident);
	}
	lua_getfield(L, resident, "inventory");
	const int saved_inventory = lua_gettop(L);
	if (!lua_istable(L, saved_inventory)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	const int inventory = lua_gettop(L);
	copy_array(L, inventory);
	const int items = lua_gettop(L);
	lua_pushnil(L);
	lua_setfield(L, resident, "inventory");
	lua_getfield(L, resident, "bootstrap_recovery_wood");
	if (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0)
		lua_rawseti(L, items, static_cast<int>(lua_objlen(L, items) + 1));
	else
		lua_pop(L, 1);
	lua_pushnil(L);
	lua_setfield(L, resident, "bootstrap_recovery_wood");
	lua_getfield(L, resident, "carried");
	const bool has_carried = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
	if (has_carried) {
		lua_rawseti(L, items, static_cast<int>(lua_objlen(L, items) + 1));
		lua_pushliteral(L, "");
		lua_setfield(L, resident, "carried");
		if (push_core_function(L, "native_village_store_jobs")) {
			lua_pushvalue(L, village_id);
			push_string_array(L, {"kind", "harvest_phase", "resident"});
			if (lua_pcall(L, 2, 1, 0) == 0 && lua_istable(L, -1)) {
				const int jobs = lua_gettop(L);
				for (std::size_t index = 1; index <= lua_objlen(L, jobs); ++index) {
					lua_rawgeti(L, jobs, static_cast<int>(index));
					const int job = lua_gettop(L);
					lua_getfield(L, job, "kind");
					const bool gather = lua_type(L, -1) == LUA_TSTRING &&
										std::string_view(lua_tostring(L, -1)) == "gather";
					lua_pop(L, 1);
					lua_getfield(L, job, "harvest_phase");
					const bool harvested =
							lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "harvested";
					lua_pop(L, 1);
					lua_getfield(L, job, "resident");
					const bool owned = lua_type(L, -1) == LUA_TSTRING &&
									   lua_equal(L, -1, resident_id);
					lua_pop(L, 1);
					if (gather && harvested && owned) {
						lua_getfield(L, job, "id");
						const int job_id = lua_gettop(L);
						if (lua_type(L, job_id) == LUA_TSTRING &&
								push_core_function(
										L, "native_village_store_set_job_fields")) {
							lua_pushvalue(L, village_id);
							lua_pushvalue(L, job_id);
							lua_createtable(L, 0, 2);
							lua_pushboolean(L, false);
							lua_setfield(L, -2, "resident");
							lua_pushboolean(L, true);
							lua_setfield(L, -2, "cargo_collected");
							if (lua_pcall(L, 3, 1, 0) != 0)
								lua_pop(L, 1);
							else
								lua_pop(L, 1);
						}
						lua_pop(L, 1);
					}
					lua_pop(L, 1);
				}
				lua_pop(L, 1);
			} else if (!lua_isnone(L, -1)) {
				lua_pop(L, 1);
			}
		}
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, object, "get_wielded_item");
	if (!lua_isfunction(L, -1))
		return;
	lua_pushvalue(L, object);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		return;
	}
	const int wielded = lua_gettop(L);
	if (!resident_item_id(L, wielded))
		goto resident_inventory_no_tool;
	{
		lua_getfield(L, resident, "transfer");
		bool drop_tool = !lua_istable(L, -1);
		if (!drop_tool) {
			lua_getfield(L, -1, "kind");
			drop_tool = lua_type(L, -1) != LUA_TSTRING ||
						std::string_view(lua_tostring(L, -1)) != "wield";
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (drop_tool) {
			lua_getfield(L, wielded, "to_string");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, wielded);
				if (lua_pcall(L, 1, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING)
					lua_rawseti(L, items, static_cast<int>(lua_objlen(L, items) + 1));
				else if (!lua_isnone(L, -1))
					lua_pop(L, 1);
			}
		}
		if (lua_objlen(L, items) > 0) {
			lua_getfield(L, village, "death_drops");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
			}
			const int drops = lua_gettop(L);
			const int index = static_cast<int>(lua_objlen(L, drops) + 1);
			lua_createtable(L, 0, 3);
			lua_pushvalue(L, resident_id);
			lua_setfield(L, -2, "resident");
			lua_pushvalue(L, position);
			lua_setfield(L, -2, "pos");
			lua_pushvalue(L, items);
			lua_setfield(L, -2, "items");
			lua_rawseti(L, drops, index);
			lua_pushvalue(L, drops);
			lua_setfield(L, village, "death_drops");
		}
		lua_getfield(L, village, "beds");
		const int beds = lua_gettop(L);
		lua_getfield(L, resident, "bed");
		const int resident_bed = lua_gettop(L);
		if (lua_istable(L, beds)) {
			lua_pushnil(L);
			while (lua_next(L, beds) != 0) {
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "resident");
					bool assigned = lua_equal(L, -1, resident_id) != 0;
					lua_pop(L, 1);
					if (!assigned && lua_istable(L, resident_bed)) {
						lua_getfield(L, -1, "pos");
						const int bed_position = lua_gettop(L);
						if (lua_istable(L, bed_position)) {
							assigned = true;
							for (const char *axis : {"x", "y", "z"}) {
								lua_getfield(L, bed_position, axis);
								lua_getfield(L, resident_bed, axis);
								const bool equal =
										lua_type(L, -1) == LUA_TNUMBER &&
										lua_type(L, -2) == LUA_TNUMBER &&
										lua_tonumber(L, -1) == lua_tonumber(L, -2);
								lua_pop(L, 2);
								if (!equal)
									assigned = false;
							}
						}
						lua_pop(L, 1);
					}
					if (assigned) {
						lua_pushnil(L);
						lua_setfield(L, -2, "resident");
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
		lua_getfield(L, village, "residents");
		if (lua_istable(L, -1)) {
			lua_pushvalue(L, resident_id);
			lua_pushnil(L);
			lua_settable(L, -3);
		}
		lua_pop(L, 1);
		if (push_core_function(L, "native_village_store_set_village_fields")) {
			lua_pushvalue(L, village_id);
			lua_createtable(L, 0, 3);
			lua_getfield(L, village, "beds");
			lua_setfield(L, -2, "beds");
			lua_getfield(L, village, "death_drops");
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
			}
			lua_setfield(L, -2, "death_drops");
			lua_getfield(L, village, "residents");
			lua_setfield(L, -2, "residents");
			if (lua_pcall(L, 2, 1, 0) == 0 && lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				if (drop_tool) {
					lua_getfield(L, object, "set_wielded_item");
					if (lua_isfunction(L, -1)) {
						lua_pushvalue(L, object);
						lua_getglobal(L, "ItemStack");
						lua_pushliteral(L, "");
						if (lua_pcall(L, 1, 1, 0) == 0) {
							if (lua_pcall(L, 2, 0, 0) != 0)
								lua_pop(L, 1);
						} else {
							lua_pop(L, 1);
						}
					} else {
						lua_pop(L, 1);
					}
				}
			} else {
				if (!lua_isnone(L, -1))
					lua_pop(L, 1);
				log_warning(L, "[fm_villagers] event=death_cleanup_deferred village=" +
									   value_string(L, village_id) +
									   " resident=" + value_string(L, resident_id) +
									   " reason=storage unavailable");
			}
		}
	}
resident_inventory_no_tool:
	return;
}

bool death_drop_position_loaded(lua_State *L, int position)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "vector");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "round");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, position);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	const int rounded = lua_gettop(L);
	if (!push_core_function(L, "get_node_or_nil")) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, rounded);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	bool loaded = lua_istable(L, -1);
	if (loaded) {
		lua_getfield(L, -1, "name");
		loaded = lua_type(L, -1) == LUA_TSTRING &&
				 std::string_view(lua_tostring(L, -1)) != "ignore";
	}
	lua_settop(L, base);
	return loaded;
}
} // namespace

int ModApiFmMob::l_native_village_flush_resident_death_drops(lua_State *L)
{
	luaL_checkstack(L, 48, "native resident death drop flush stack");
	if (!valid_id(L, 1) || !push_store_fields(L, 1, {"beds", "death_drops", "residents"}))
		return 0;
	const int village = lua_gettop(L);
	lua_getfield(L, village, "residents");
	const int residents = lua_gettop(L);
	std::vector<std::string> legacy_ids;
	if (lua_istable(L, residents)) {
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
				lua_getfield(L, -1, "death_drops");
				const bool has_legacy = !lua_isnil(L, -1);
				lua_pop(L, 1);
				if (has_legacy)
					legacy_ids.push_back(value_string(L, -2));
			}
			lua_pop(L, 1);
		}
	}
	std::sort(legacy_ids.begin(), legacy_ids.end());
	for (const std::string &legacy_id : legacy_ids) {
		const int base = lua_gettop(L);
		lua_pushlstring(L, legacy_id.data(), legacy_id.size());
		const int resident_id = lua_gettop(L);
		lua_pushvalue(L, resident_id);
		lua_gettable(L, residents);
		const int resident = lua_gettop(L);
		if (!lua_istable(L, resident))
			return 0;
		lua_getfield(L, resident, "death_drops");
		const int legacy = lua_gettop(L);
		if (!lua_istable(L, legacy))
			return 0;
		lua_getfield(L, legacy, "items");
		const int items = lua_gettop(L);
		lua_getfield(L, legacy, "pos");
		const int position = lua_gettop(L);
		if (!lua_istable(L, items) || !lua_istable(L, position))
			return 0;
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, position, axis);
			const bool valid =
					lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
			lua_pop(L, 1);
			if (!valid)
				return 0;
		}
		if (lua_objlen(L, items) > 0) {
			lua_getfield(L, village, "death_drops");
			const int drops = lua_gettop(L);
			if (lua_isnil(L, drops)) {
				lua_pop(L, 1);
				lua_newtable(L);
				lua_pushvalue(L, -1);
				lua_setfield(L, village, "death_drops");
			} else if (!lua_istable(L, drops)) {
				return 0;
			}
			const int stable_drops = lua_gettop(L);
			append_resident_drop(L, stable_drops, resident_id, position, items);
		}
		lua_getfield(L, village, "beds");
		const int beds = lua_gettop(L);
		release_legacy_bed(L, beds, resident_id, resident);
		lua_pushvalue(L, resident_id);
		lua_pushnil(L);
		lua_settable(L, residents);
		lua_getfield(L, village, "death_drops");
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, village, "death_drops");
		}
		const int drops = lua_gettop(L);
		lua_createtable(L, 0, 3);
		lua_getfield(L, village, "beds");
		lua_setfield(L, -2, "beds");
		lua_pushvalue(L, drops);
		lua_setfield(L, -2, "death_drops");
		lua_getfield(L, village, "residents");
		lua_setfield(L, -2, "residents");
		const int fields = lua_gettop(L);
		const bool saved = persist_village_fields(L, 1, fields);
		lua_settop(L, base);
		if (!saved)
			return 0;
	}
	lua_settop(L, 2);
	lua_getfield(L, village, "death_drops");
	const int drops = lua_gettop(L);
	if (lua_isnil(L, drops))
		return 0;
	if (!lua_istable(L, drops))
		return 0;
	while (lua_objlen(L, drops) > 0) {
		const int base = lua_gettop(L);
		lua_rawgeti(L, drops, 1);
		const int pending = lua_gettop(L);
		if (!lua_istable(L, pending))
			return 0;
		lua_getfield(L, pending, "items");
		const int items = lua_gettop(L);
		lua_getfield(L, pending, "pos");
		const int position = lua_gettop(L);
		if (!lua_istable(L, items) || !lua_istable(L, position))
			return 0;
		if (!death_drop_position_loaded(L, position))
			break;
		while (lua_objlen(L, items) > 0) {
			const std::size_t count = lua_objlen(L, items);
			lua_rawgeti(L, items, static_cast<int>(count));
			const int item = lua_gettop(L);
			lua_pushnil(L);
			lua_rawseti(L, items, static_cast<int>(count));
			lua_createtable(L, 0, 1);
			lua_pushvalue(L, drops);
			lua_setfield(L, -2, "death_drops");
			const int fields = lua_gettop(L);
			const bool recorded = persist_village_fields(L, 1, fields);
			lua_settop(L, item);
			if (!recorded) {
				lua_pushvalue(L, item);
				lua_rawseti(L, items, static_cast<int>(lua_objlen(L, items) + 1));
				lua_settop(L, base);
				return 0;
			}
			if (!push_core_function(L, "add_item")) {
				lua_pushvalue(L, item);
				lua_rawseti(L, items, static_cast<int>(lua_objlen(L, items) + 1));
				lua_settop(L, base);
				return 0;
			}
			lua_pushvalue(L, position);
			lua_pushvalue(L, item);
			if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
				if (!lua_isnone(L, -1))
					lua_pop(L, 1);
				lua_pushvalue(L, item);
				lua_rawseti(L, items, static_cast<int>(lua_objlen(L, items) + 1));
				lua_createtable(L, 0, 1);
				lua_pushvalue(L, drops);
				lua_setfield(L, -2, "death_drops");
				const int fields = lua_gettop(L);
				persist_village_fields(L, 1, fields);
				lua_settop(L, base);
				return 0;
			}
			lua_settop(L, item - 1);
		}
		const std::size_t count = lua_objlen(L, drops);
		for (std::size_t index = 1; index < count; ++index) {
			lua_rawgeti(L, drops, static_cast<int>(index + 1));
			lua_rawseti(L, drops, static_cast<int>(index));
		}
		lua_pushnil(L);
		lua_rawseti(L, drops, static_cast<int>(count));
		lua_createtable(L, 0, 1);
		lua_pushvalue(L, drops);
		lua_setfield(L, -2, "death_drops");
		const int fields = lua_gettop(L);
		const bool saved = persist_village_fields(L, 1, fields);
		lua_settop(L, base);
		if (!saved)
			return 0;
	}
	return 0;
}

int ModApiFmMob::l_native_village_activate_resident(lua_State *L)
{
	luaL_checkstack(L, 32, "native resident activation stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 3) || !lua_istable(L, 4) ||
			!lua_istable(L, 5) || !lua_istable(L, 6))
		return 0;
	bool ids_valid = true;
	lua_getfield(L, 1, "village_id");
	const bool village_valid = valid_id(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "resident_id");
	const bool resident_valid = valid_id(L, -1);
	lua_pop(L, 1);
	ids_valid = village_valid && resident_valid;
	if (!ids_valid) {
		if (!push_core_function(L, "deserialize"))
			return 0;
		lua_pushvalue(L, 2);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
			return 0;
		const int state = lua_gettop(L);
		lua_getfield(L, state, "version");
		const bool version_valid =
				lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1.0;
		lua_pop(L, 1);
		lua_getfield(L, state, "village");
		const bool saved_village_valid = valid_id(L, -1);
		lua_getfield(L, state, "resident");
		const bool saved_resident_valid = valid_id(L, -1);
		if (!version_valid || !saved_village_valid || !saved_resident_valid)
			return 0;
		lua_setfield(L, 1, "resident_id");
		lua_pushvalue(L, state);
		lua_getfield(L, -1, "village");
		lua_remove(L, -2);
		lua_setfield(L, 1, "village_id");
		lua_pop(L, 1);
	}
	lua_getfield(L, 1, "village_id");
	const int village_id = lua_gettop(L);
	lua_getfield(L, 1, "resident_id");
	const int resident_id = lua_gettop(L);
	const std::string key =
			value_string(L, village_id) + ":" + value_string(L, resident_id);
	lua_getfield(L, 1, "object");
	const int object = lua_gettop(L);
	lua_pushlstring(L, key.data(), key.size());
	lua_gettable(L, 4);
	if (lua_toboolean(L, -1)) {
		log_warning(L, "[freeminer_villagers] duplicate active resident " + key);
		return 0;
	}
	lua_pop(L, 1);
	if (!push_core_function(L, "native_village_store_field"))
		return 0;
	lua_pushvalue(L, village_id);
	lua_pushliteral(L, "residents");
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		return 0;
	}
	const int residents = lua_gettop(L);
	if (!push_core_function(L, "native_village_store_resident"))
		return 0;
	lua_pushvalue(L, village_id);
	lua_pushvalue(L, resident_id);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return 0;
	const int resident = lua_gettop(L);
	lua_createtable(L, 0, 2);
	const int village = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_setfield(L, village, "id");
	lua_pushvalue(L, residents);
	lua_setfield(L, village, "residents");
	lua_getfield(L, 3, "ensure_resident_name");
	if (!lua_isfunction(L, -1))
		return 0;
	lua_pushvalue(L, village);
	lua_pushvalue(L, resident_id);
	if (lua_pcall(L, 2, 2, 0) != 0)
		return 0;
	const int display_name = lua_gettop(L) - 1;
	const bool name_changed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, resident, "spawned");
	const bool already_marked = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, resident, "spawn_outcome");
	const bool has_spawn_outcome = !lua_isnil(L, -1);
	lua_pop(L, 1);
	const bool resident_changed = !already_marked || has_spawn_outcome;
	if (name_changed || resident_changed) {
		if (!push_core_function(L, "native_village_store_set_resident_fields"))
			return 0;
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_createtable(L, 0, name_changed ? 2 : 1);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "spawned");
		if (name_changed) {
			lua_pushvalue(L, display_name);
			lua_setfield(L, -2, "name");
		}
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			if (lua_type(L, -1) != LUA_TNONE)
				lua_pop(L, 1);
			log_warning(L,
					"[freeminer_villagers] could not persist activated resident " + key);
		} else {
			lua_pop(L, 1);
			if (resident_changed &&
					push_core_function(L, "native_village_store_clear_resident_fields")) {
				lua_pushvalue(L, village_id);
				lua_pushvalue(L, resident_id);
				lua_createtable(L, 1, 0);
				lua_pushliteral(L, "spawn_outcome");
				lua_rawseti(L, -2, 1);
				if (lua_pcall(L, 3, 1, 0) != 0)
					lua_pop(L, 1);
				else
					lua_pop(L, 1);
			}
		}
	}
	lua_pushlstring(L, key.data(), key.size());
	lua_pushvalue(L, object);
	lua_settable(L, 4);
	lua_createtable(L, 0, 3);
	const int worker = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_setfield(L, worker, "village");
	lua_pushvalue(L, resident_id);
	lua_setfield(L, worker, "resident");
	lua_pushvalue(L, object);
	lua_setfield(L, worker, "object");
	lua_pushvalue(L, worker);
	lua_rawseti(L, 5, static_cast<int>(lua_objlen(L, 5) + 1));
	lua_pushvalue(L, object);
	lua_pushvalue(L, worker);
	lua_settable(L, 6);
	if (lua_toboolean(L, 7) && push_core_function(L, "native_mob_worker_scheduler_add")) {
		lua_pushvalue(L, 7);
		lua_pushvalue(L, worker);
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	}
	lua_getfield(L, object, "set_properties");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, object);
		lua_createtable(L, 0, 1);
		if (!lua_isnil(L, display_name))
			lua_pushvalue(L, display_name);
		else
			lua_pushvalue(L, resident_id);
		lua_setfield(L, -2, "nametag");
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_deactivate_resident(lua_State *L)
{
	luaL_checkstack(L, 24, "native resident deactivation stack");
	if (lua_type(L, 2) != LUA_TSTRING ||
			std::string_view(lua_tostring(L, 2)) != "freeminer_villagers:villager" ||
			!lua_istable(L, 3) || !lua_istable(L, 4) || !lua_istable(L, 5) ||
			!lua_istable(L, 6) || !lua_istable(L, 7) || !lua_istable(L, 8))
		return 0;
	lua_getfield(L, 3, "village_id");
	const bool village_valid = valid_id(L, -1);
	const int village_id = lua_gettop(L);
	lua_getfield(L, 3, "resident_id");
	const bool resident_valid = valid_id(L, -1);
	const int resident_id = lua_gettop(L);
	if (!village_valid || !resident_valid)
		return 0;
	const std::string key =
			value_string(L, village_id) + ":" + value_string(L, resident_id);
	lua_getfield(L, 8, "cancel_route_queries_for_object");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 1);
		if (lua_pcall(L, 1, 0, 0) != 0)
			lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_pushlstring(L, key.data(), key.size());
	lua_gettable(L, 4);
	const bool same_active = !lua_isnil(L, -1) && lua_equal(L, -1, 1) != 0;
	lua_pop(L, 1);
	if (same_active) {
		lua_pushlstring(L, key.data(), key.size());
		lua_pushnil(L);
		lua_settable(L, 4);
	}
	lua_pushvalue(L, 1);
	lua_gettable(L, 6);
	const int worker = lua_gettop(L);
	if (lua_istable(L, worker)) {
		if (lua_toboolean(L, 9) &&
				push_core_function(L, "native_mob_worker_scheduler_remove")) {
			lua_pushvalue(L, 9);
			lua_pushvalue(L, worker);
			if (lua_pcall(L, 2, 0, 0) != 0)
				lua_pop(L, 1);
		}
		lua_pushvalue(L, 1);
		lua_pushnil(L);
		lua_settable(L, 6);
		const std::size_t count = lua_objlen(L, 5);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, 5, static_cast<int>(index));
			const bool matches = lua_equal(L, -1, worker) != 0;
			lua_pop(L, 1);
			if (!matches)
				continue;
			for (std::size_t next = index; next < count; ++next) {
				lua_rawgeti(L, 5, static_cast<int>(next + 1));
				lua_rawseti(L, 5, static_cast<int>(next));
			}
			lua_pushnil(L);
			lua_rawseti(L, 5, static_cast<int>(count));
			break;
		}
	}
	lua_pushvalue(L, 1);
	lua_gettable(L, 7);
	const int travel = lua_gettop(L);
	if (lua_istable(L, travel)) {
		lua_getfield(L, 8, "release");
		if (lua_isfunction(L, -1)) {
			lua_getfield(L, travel, "village");
			lua_getfield(L, travel, "resident");
			lua_getfield(L, travel, "job");
			if (lua_istable(L, -1))
				lua_getfield(L, -1, "id");
			else
				lua_pushnil(L);
			lua_remove(L, -2);
			lua_getfield(L, travel, "token");
			if (lua_pcall(L, 4, 0, 0) != 0)
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushvalue(L, 1);
	lua_pushnil(L);
	lua_settable(L, 7);
	return 0;
}

int ModApiFmMob::l_native_village_resident_rightclick(lua_State *L)
{
	if (!is_villager_species(L, 3) || !lua_istable(L, 5) ||
			!push_resident_adapter(L, 1, 4)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, 5, "open_villager");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, resident);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 2, 1, 0) != 0) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
	}
	return 1;
}

int ModApiFmMob::l_native_village_resident_punch(lua_State *L)
{
	if (is_villager_species(L, 7) && lua_istable(L, 9) &&
			push_resident_adapter(L, 1, 8)) {
		const int resident = lua_gettop(L);
		lua_getfield(L, 9, "on_villager_punch");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, resident);
			lua_pushvalue(L, 2);
			if (lua_pcall(L, 2, 0, 0) != 0)
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_village_resident_death(lua_State *L)
{
	luaL_checkstack(L, 64, "native resident death cleanup stack");
	if (is_villager_species(L, 3))
		drop_resident_inventory(L, 1, 4, 5);
	return 0;
}
