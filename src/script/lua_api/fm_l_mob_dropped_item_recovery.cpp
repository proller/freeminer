// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace
{
int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

bool readCoordinate(lua_State *L, int table, const char *axis, lua_Number *value)
{
	lua_getfield(L, table, axis);
	const bool valid =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	if (valid)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return valid;
}

void pushPosition(lua_State *L, lua_Number x, lua_Number y, lua_Number z)
{
	lua_createtable(L, 0, 3);
	lua_pushnumber(L, x);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, z);
	lua_setfield(L, -2, "z");
}

bool samePosition(lua_State *L, int left, int right)
{
	left = absoluteIndex(L, left);
	right = absoluteIndex(L, right);
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, left, axis);
		lua_getfield(L, right, axis);
		const bool equal = lua_type(L, -2) == LUA_TNUMBER &&
						   lua_type(L, -1) == LUA_TNUMBER &&
						   lua_tonumber(L, -2) == lua_tonumber(L, -1);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

bool safeNodePosition(lua_State *L, int api, int position)
{
	const int base = lua_gettop(L);
	lua_getfield(L, api, "is_safe_node_position");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, position);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	const bool result = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return result;
}

bool walkableSupport(lua_State *L, int api, int position)
{
	if (!safeNodePosition(L, api, position))
		return false;
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, position);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "name");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_remove(L, -2);
	if (!lua_istable(L, -1) || lua_type(L, -2) != LUA_TSTRING) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, -2);
	lua_gettable(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "walkable");
	const bool result = lua_toboolean(L, -1) != 0;
	lua_settop(L, base);
	return result;
}

bool pickupVisible(lua_State *L, int api, int worker, int item, int item_node,
		bool allow_harvest_obstruction)
{
	worker = absoluteIndex(L, worker);
	item = absoluteIndex(L, item);
	item_node = absoluteIndex(L, item_node);
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "line_of_sight");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, worker);
		lua_pushvalue(L, item);
		if (lua_pcall(L, 2, 2, 0) == 0) {
			const bool visible = lua_toboolean(L, -2) != 0;
			const int blocked = lua_gettop(L);
			if (visible ||
					(lua_istable(L, blocked) && samePosition(L, blocked, item_node))) {
				lua_settop(L, base);
				return true;
			}
			lua_Number item_y = 0;
			lua_Number node_y = 0;
			readCoordinate(L, item, "y", &item_y);
			readCoordinate(L, item_node, "y", &node_y);
			lua_Number support_x = 0;
			lua_Number support_z = 0;
			readCoordinate(L, item_node, "x", &support_x);
			readCoordinate(L, item_node, "z", &support_z);
			pushPosition(L, support_x, node_y - 1, support_z);
			const int support = lua_gettop(L);
			if (lua_istable(L, blocked) && item_y <= node_y - 0.15 &&
					samePosition(L, blocked, support) &&
					walkableSupport(L, api, support)) {
				lua_settop(L, base);
				return true;
			}
		}
	}
	lua_settop(L, base);

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "raycast");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, worker);
	lua_pushvalue(L, item);
	lua_pushboolean(L, false);
	lua_pushboolean(L, false);
	lua_call(L, 4, 3);
	const int iterator = lua_gettop(L) - 2;
	if (!lua_isfunction(L, iterator)) {
		lua_settop(L, base);
		return false;
	}
	bool saw_terrain_obstruction = false;
	while (true) {
		lua_pushvalue(L, iterator);
		lua_pushvalue(L, iterator + 1);
		lua_pushvalue(L, iterator + 2);
		lua_call(L, 2, 1);
		if (lua_isnil(L, -1)) {
			lua_settop(L, base);
			return saw_terrain_obstruction;
		}
		const int pointed = lua_gettop(L);
		lua_getfield(L, pointed, "type");
		const bool object = lua_type(L, -1) == LUA_TSTRING &&
							std::string_view(lua_tostring(L, -1)) == "object";
		const bool node = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "node";
		lua_pop(L, 1);
		if (object) {
			lua_settop(L, base);
			return false;
		}
		if (node) {
			lua_getfield(L, pointed, "under");
			const int under = lua_gettop(L);
			if (lua_istable(L, under) && samePosition(L, under, item_node)) {
				lua_settop(L, base);
				return true;
			}
			if (!allow_harvest_obstruction || saw_terrain_obstruction) {
				lua_settop(L, base);
				return false;
			}
			saw_terrain_obstruction = true;
			allow_harvest_obstruction = false;
			lua_Number item_y = 0;
			lua_Number node_y = 0;
			lua_Number support_x = 0;
			lua_Number support_z = 0;
			readCoordinate(L, item, "y", &item_y);
			readCoordinate(L, item_node, "y", &node_y);
			readCoordinate(L, item_node, "x", &support_x);
			readCoordinate(L, item_node, "z", &support_z);
			pushPosition(L, support_x, node_y - 1, support_z);
			const int support = lua_gettop(L);
			if (samePosition(L, under, support)) {
				const bool result =
						item_y <= node_y - 0.15 && walkableSupport(L, api, support);
				lua_settop(L, base);
				return result;
			}
		}
		lua_settop(L, pointed - 1);
	}
}

bool callObjectMethod(lua_State *L, int object, const char *method, int results)
{
	object = absoluteIndex(L, object);
	lua_getfield(L, object, method);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	return lua_pcall(L, 1, results, 0) == 0;
}

bool callObjectMethodWithValue(
		lua_State *L, int object, const char *method, int value, int results)
{
	object = absoluteIndex(L, object);
	value = absoluteIndex(L, value);
	lua_getfield(L, object, method);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	lua_pushvalue(L, value);
	return lua_pcall(L, 2, results, 0) == 0;
}

bool callApi(
		lua_State *L, const char *method, const std::vector<int> &arguments, int results)
{
	const int base = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), method);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	if (lua_pcall(L, static_cast<int>(arguments.size()), results, 0) != 0) {
		lua_settop(L, base);
		return false;
	}
	return true;
}

bool validItemName(lua_State *L, int index)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *name = lua_tolstring(L, index, &length);
	const char *separator = static_cast<const char *>(std::memchr(name, ':', length));
	if (!separator || separator == name || separator == name + length - 1 ||
			std::memchr(separator + 1, ':', name + length - separator - 1))
		return false;
	for (std::size_t offset = 0; offset < length; ++offset) {
		const unsigned char value = static_cast<unsigned char>(name[offset]);
		if (value == ':')
			continue;
		if (!((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
					(value >= '0' && value <= '9') || value == '_' || value == '-'))
			return false;
	}
	return true;
}

void pushFieldList(lua_State *L, std::initializer_list<const char *> fields)
{
	lua_createtable(L, static_cast<int>(fields.size()), 0);
	int index = 1;
	for (const char *field : fields) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, index++);
	}
}

int pushFailure(lua_State *L, const char *reason)
{
	lua_pushnil(L);
	lua_pushstring(L, reason);
	return 2;
}

int pushPickupFailure(lua_State *L, const char *reason)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, reason);
	return 2;
}
} // namespace

int ModApiFmMob::l_native_mob_register_dropped_item_recovery_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_gather_pickup_visible, 1);
	lua_setfield(L, 1, "gather_pickup_visible");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_reconcile_dropped_transfer, 1);
	lua_setfield(L, 1, "reconcile_dropped_transfer");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_pickup_dropped_item, 1);
	lua_setfield(L, 1, "pickup_dropped_item");
	lua_pushcfunction(L, l_native_mob_acknowledge_missing_dropped_transfer);
	lua_setfield(L, 1, "acknowledge_missing_dropped_transfer");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, l_native_mob_recover_gather_harvest, 2);
	lua_setfield(L, 1, "recover_gather_harvest");
	return 0;
}

int ModApiFmMob::l_native_mob_gather_pickup_visible(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	lua_Number x = 0;
	lua_Number y = 0;
	lua_Number z = 0;
	if (!readCoordinate(L, 2, "x", &x) || !readCoordinate(L, 2, "y", &y) ||
			!readCoordinate(L, 2, "z", &z)) {
		lua_pushboolean(L, false);
		return 1;
	}
	pushPosition(L, std::floor(x + 0.5), std::floor(y + 0.5), std::floor(z + 0.5));
	const int item_node = lua_gettop(L);
	const int api = lua_upvalueindex(1);
	const bool safe = safeNodePosition(L, api, item_node);
	const bool visible =
			safe && pickupVisible(L, api, 1, 2, item_node, lua_toboolean(L, 3) != 0);
	lua_pushboolean(L, visible);
	return 1;
}

int ModApiFmMob::l_native_mob_pickup_dropped_item(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 5) != LUA_TSTRING || lua_objlen(L, 5) > 64 ||
			!validItemName(L, 7))
		return pushPickupFailure(L, "invalid pickup");
	lua_Integer count = 1;
	if (!lua_isnil(L, 8)) {
		if (lua_type(L, 8) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 8)) ||
				std::floor(lua_tonumber(L, 8)) != lua_tonumber(L, 8) ||
				lua_tonumber(L, 8) < 1 || lua_tonumber(L, 8) > 65535)
			return pushPickupFailure(L, "invalid pickup count");
		count = static_cast<lua_Integer>(lua_tonumber(L, 8));
	}
	if (lua_isnil(L, 6))
		return pushPickupFailure(L, "item unavailable");
	const int base = lua_gettop(L);
	pushCoreFunction(L, "native_village_store_fields");
	lua_pushvalue(L, 1);
	pushFieldList(L, {"next_transfer", "residents", "resource_areas"});
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "unknown resident");
	}
	const int village = lua_gettop(L);
	lua_getfield(L, village, "next_transfer");
	const int next_transfer = lua_gettop(L);
	lua_getfield(L, village, "residents");
	const int residents = lua_gettop(L);
	if (!lua_istable(L, residents)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "unknown resident");
	}
	lua_getfield(L, residents, lua_tostring(L, 2));
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "unknown resident");
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	const bool has_transfer = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_transfer) {
		lua_settop(L, base);
		return pushPickupFailure(L, "unreconciled transfer");
	}
	lua_getfield(L, resident, "carried");
	const bool already_carrying =
			lua_toboolean(L, -1) &&
			!(lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	if (already_carrying) {
		lua_settop(L, base);
		return pushPickupFailure(L, "resident already carrying");
	}
	if (!callApi(L, "has_job_lease", {1, 2, 3, 4}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "lease not held");
	}
	lua_pop(L, 1);
	pushCoreFunction(L, "native_village_store_job_fields");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 3);
	pushFieldList(L, {"kind", "actor", "drop_name", "expected", "harvest_phase",
							 "source_guid", "area_id", "work_pos", "resident"});
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item not authorized by gather job");
	}
	const int job = lua_gettop(L);
	lua_getfield(L, job, "kind");
	const bool gather = lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "gather";
	lua_pop(L, 1);
	lua_getfield(L, job, "actor");
	const bool actor_matches = lua_rawequal(L, -1, 5) != 0;
	lua_pop(L, 1);
	lua_getfield(L, job, "drop_name");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, job, "expected");
		if (lua_istable(L, -1))
			lua_getfield(L, -1, "name");
		else
			lua_pushnil(L);
		lua_remove(L, -2);
	}
	const bool drop_matches = lua_rawequal(L, -1, 7) != 0;
	lua_pop(L, 1);
	if (!gather || !actor_matches || !drop_matches) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item not authorized by gather job");
	}
	lua_getfield(L, job, "area_id");
	const int area_id = lua_gettop(L);
	lua_getfield(L, village, "resource_areas");
	const int areas = lua_gettop(L);
	int area = 0;
	if (lua_istable(L, areas)) {
		const std::size_t area_count = lua_objlen(L, areas);
		for (std::size_t index = 1; index <= area_count; ++index) {
			lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "id");
				const bool id_matches = lua_rawequal(L, -1, area_id) != 0;
				lua_pop(L, 1);
				lua_getfield(L, -1, "actor");
				const bool area_actor_matches = lua_rawequal(L, -1, 5) != 0;
				lua_pop(L, 1);
				if (id_matches && area_actor_matches) {
					area = lua_gettop(L);
					break;
				}
			}
			lua_pop(L, 1);
		}
	}
	if (!area) {
		lua_settop(L, base);
		return pushPickupFailure(L, "resource area changed");
	}
	if (!callApi(L, "get_active_resident", {1, 2}, 1) || lua_isnil(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	const int worker = lua_gettop(L);
	if (!callObjectMethod(L, worker, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	const int worker_position = lua_gettop(L);
	if (!callObjectMethod(L, 6, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	const int item_position = lua_gettop(L);
	if (!callObjectMethod(L, 6, "get_guid", 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	const int guid = lua_gettop(L);
	if (!callObjectMethod(L, 6, "get_luaentity", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	const int entity = lua_gettop(L);
	lua_getfield(L, entity, "name");
	const bool standard_item = lua_type(L, -1) == LUA_TSTRING &&
							   std::string_view(lua_tostring(L, -1)) == "__builtin:item";
	lua_pop(L, 1);
	lua_getfield(L, entity, "itemstring");
	const bool has_itemstring = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	lua_getfield(L, entity, "set_item");
	const bool can_set_item = lua_isfunction(L, -1);
	lua_pop(L, 1);
	if (!standard_item || !has_itemstring || !can_set_item) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	lua_getfield(L, job, "harvest_phase");
	const bool harvested = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "harvested";
	lua_pop(L, 1);
	lua_getfield(L, job, "source_guid");
	const bool exact_harvest_drop = harvested && lua_rawequal(L, -1, guid) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, exact_harvest_drop);
	const int allow_obstruction = lua_gettop(L);
	lua_Number worker_x = 0, worker_y = 0, worker_z = 0;
	lua_Number item_x = 0, item_y = 0, item_z = 0;
	if (!readCoordinate(L, worker_position, "x", &worker_x) ||
			!readCoordinate(L, worker_position, "y", &worker_y) ||
			!readCoordinate(L, worker_position, "z", &worker_z) ||
			!readCoordinate(L, item_position, "x", &item_x) ||
			!readCoordinate(L, item_position, "y", &item_y) ||
			!readCoordinate(L, item_position, "z", &item_z)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item unavailable");
	}
	const lua_Number dx = item_x - worker_x;
	const lua_Number dy = item_y - worker_y;
	const lua_Number dz = item_z - worker_z;
	const lua_Number pickup_distance = exact_harvest_drop ? 6.76 : 2.25;
	if (dx * dx + dy * dy + dz * dz > pickup_distance) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item out of reach");
	}
	pushPosition(L, std::floor(item_x + 0.5), std::floor(item_y + 0.5),
			std::floor(item_z + 0.5));
	const int item_node = lua_gettop(L);
	if (!safeNodePosition(L, lua_upvalueindex(1), item_node)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item outside node API range");
	}
	lua_getfield(L, area, "kind");
	const bool field = lua_type(L, -1) == LUA_TSTRING &&
					   std::string_view(lua_tostring(L, -1)) == "field";
	lua_pop(L, 1);
	lua_getfield(L, area, "min");
	const int minimum = lua_gettop(L);
	lua_getfield(L, area, "max");
	const int maximum = lua_gettop(L);
	for (const char *axis : {"x", "y", "z"}) {
		lua_Number value = 0, min_value = 0, max_value = 0;
		if (!readCoordinate(L, item_node, axis, &value) ||
				!readCoordinate(L, minimum, axis, &min_value) ||
				!readCoordinate(L, maximum, axis, &max_value) ||
				(std::string_view(axis) == "y" && field && (value -= 1) < min_value) ||
				value < min_value || value > max_value) {
			lua_settop(L, base);
			return pushPickupFailure(L, "item outside resource area");
		}
	}
	lua_getfield(L, job, "work_pos");
	const int work = lua_gettop(L);
	lua_Number work_x = 0, work_y = 0, work_z = 0;
	if (!lua_istable(L, work) || !readCoordinate(L, work, "x", &work_x) ||
			!readCoordinate(L, work, "y", &work_y) ||
			!readCoordinate(L, work, "z", &work_z)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item too far from worksite");
	}
	const lua_Number wx = item_x - work_x;
	const lua_Number wy = item_y - work_y;
	const lua_Number wz = item_z - work_z;
	const lua_Number work_distance = exact_harvest_drop ? 6.76 : 6.25;
	if (wx * wx + wy * wy + wz * wz > work_distance) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item too far from worksite");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	lua_pushvalue(L, item_node);
	lua_pushvalue(L, 5);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item protected");
	}
	lua_pop(L, 1);
	if (!callApi(L, "gather_pickup_visible",
				{worker_position, item_position, allow_obstruction}, 1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item obstructed");
	}
	lua_pop(L, 1);
	lua_getglobal(L, "ItemStack");
	lua_getfield(L, entity, "itemstring");
	if (!lua_isfunction(L, -2)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	lua_call(L, 1, 1);
	const int source = lua_gettop(L);
	if (!callObjectMethod(L, source, "is_empty", 1) || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, source, "get_name", 1) || !lua_rawequal(L, -1, 7)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, source, "to_string", 1) || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	const int before = lua_gettop(L);
	lua_getfield(L, source, "take_item");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	lua_pushvalue(L, source);
	lua_pushinteger(L, count);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_isuserdata(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	const int taken_stack = lua_gettop(L);
	if (!callObjectMethod(L, taken_stack, "to_string", 1) ||
			lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	const int taken = lua_gettop(L);
	if (!callObjectMethod(L, source, "to_string", 1) || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		return pushPickupFailure(L, "item changed");
	}
	const int after = lua_gettop(L);
	lua_Number sequence_number = lua_type(L, next_transfer) == LUA_TNUMBER
										 ? lua_tonumber(L, next_transfer)
										 : 1;
	if (sequence_number == 0)
		sequence_number = 1;
	if (!std::isfinite(sequence_number) || sequence_number < 1 ||
			std::floor(sequence_number) != sequence_number ||
			sequence_number > 2147483647) {
		lua_settop(L, base);
		return pushPickupFailure(L, "transfer id limit reached");
	}
	const lua_Integer sequence = static_cast<lua_Integer>(sequence_number);
	lua_createtable(L, 0, 9);
	const int transfer = lua_gettop(L);
	lua_pushinteger(L, sequence);
	lua_setfield(L, transfer, "id");
	lua_pushliteral(L, "dropped");
	lua_setfield(L, transfer, "kind");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, transfer, "phase");
	lua_pushvalue(L, guid);
	lua_setfield(L, transfer, "guid");
	lua_pushvalue(L, 5);
	lua_setfield(L, transfer, "actor");
	lua_pushvalue(L, area_id);
	lua_setfield(L, transfer, "area_id");
	lua_pushvalue(L, 3);
	lua_setfield(L, transfer, "job_id");
	lua_pushvalue(L, before);
	lua_setfield(L, transfer, "before");
	lua_pushvalue(L, after);
	lua_setfield(L, transfer, "after");
	lua_pushliteral(L, "");
	lua_setfield(L, transfer, "carried_before");
	lua_pushvalue(L, taken);
	lua_setfield(L, transfer, "carried_after");
	lua_pushvalue(L, transfer);
	lua_setfield(L, resident, "transfer");
	lua_pushvalue(L, 2);
	lua_setfield(L, job, "resident");
	lua_pushinteger(L, sequence + 1);
	lua_setfield(L, village, "next_transfer");
	pushCoreFunction(L, "native_village_store_set_village_fields");
	lua_pushvalue(L, 1);
	lua_createtable(L, 0, 2);
	lua_pushinteger(L, sequence + 1);
	lua_setfield(L, -2, "next_transfer");
	lua_pushvalue(L, residents);
	lua_setfield(L, -2, "residents");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "could not save dropped-item pickup intent");
	}
	lua_pop(L, 1);
	pushCoreFunction(L, "native_village_store_set_job_fields");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 3);
	lua_createtable(L, 0, 1);
	lua_pushvalue(L, 2);
	lua_setfield(L, -2, "resident");
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "could not save dropped-item pickup intent");
	}
	lua_pop(L, 1);
	if (!callApi(L, "has_job_lease", {1, 2, 3, 4}, 1) || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_pop(L, 1);
	if (!callApi(L, "get_active_resident", {1, 2}, 1) || !lua_equal(L, -1, worker)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, 6, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	const int current_item_position = lua_gettop(L);
	if (!callObjectMethod(L, worker, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	const int current_worker_position = lua_gettop(L);
	if (!callObjectMethod(L, 6, "get_guid", 1) || !lua_rawequal(L, -1, guid)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethod(L, 6, "get_luaentity", 1) || !lua_rawequal(L, -1, entity)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_pop(L, 1);
	lua_getfield(L, entity, "itemstring");
	const bool unchanged_stack = lua_rawequal(L, -1, before) != 0;
	lua_pop(L, 1);
	if (!unchanged_stack || !samePosition(L, current_item_position, item_position) ||
			!samePosition(L, current_worker_position, worker_position)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	lua_pushvalue(L, item_node);
	lua_pushvalue(L, 5);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_pop(L, 1);
	if (!callApi(L, "gather_pickup_visible",
				{current_worker_position, current_item_position, allow_obstruction}, 1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item changed");
	}
	lua_pop(L, 1);
	if (!callObjectMethodWithValue(L, entity, "set_item", after, 0)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item rejected update");
	}
	lua_getfield(L, entity, "itemstring");
	const bool accepted = lua_rawequal(L, -1, after) != 0;
	lua_pop(L, 1);
	if (!accepted) {
		lua_settop(L, base);
		return pushPickupFailure(L, "pickup prepared but item rejected update");
	}
	if (lua_objlen(L, after) != 0) {
		if (!callObjectMethod(L, 6, "get_pos", 1) || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "pickup prepared but source disappeared");
		}
		lua_pop(L, 1);
		if (!callObjectMethod(L, 6, "get_guid", 1) || !lua_rawequal(L, -1, guid)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "pickup prepared but source disappeared");
		}
		lua_pop(L, 1);
		if (!callObjectMethod(L, 6, "get_luaentity", 1) || !lua_rawequal(L, -1, entity)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "pickup prepared but source disappeared");
		}
		lua_pop(L, 1);
	} else {
		if (!callObjectMethod(L, 6, "remove", 0)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "pickup prepared but source disappeared");
		}
	}
	lua_pushvalue(L, taken);
	lua_setfield(L, resident, "carried");
	lua_pushliteral(L, "committed");
	lua_setfield(L, transfer, "phase");
	pushCoreFunction(L, "native_village_store_set_resident_fields");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, taken);
	lua_setfield(L, -2, "carried");
	lua_pushvalue(L, transfer);
	lua_setfield(L, -2, "transfer");
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(
				L, "pickup applied but committed transfer could not be saved");
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	lua_pushinteger(L, sequence);
	return 2;
}

int ModApiFmMob::l_native_mob_acknowledge_missing_dropped_transfer(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TNUMBER) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "transfer is not an eligible committed removal");
		return 2;
	}
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_resident");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "transfer is not an eligible committed removal");
		return 2;
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "transfer is not an eligible committed removal");
		return 2;
	}
	const int transfer = lua_gettop(L);
	lua_getfield(L, transfer, "kind");
	const bool dropped = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "dropped";
	lua_pop(L, 1);
	lua_getfield(L, transfer, "phase");
	const bool committed = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "committed";
	lua_pop(L, 1);
	lua_getfield(L, transfer, "after");
	const bool removed = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0;
	lua_pop(L, 1);
	lua_getfield(L, transfer, "id");
	const bool same_id =
			lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == lua_tonumber(L, 4);
	lua_pop(L, 1);
	lua_getfield(L, transfer, "actor");
	const bool same_actor = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 3);
	lua_pop(L, 1);
	lua_getfield(L, resident, "carried");
	lua_getfield(L, transfer, "carried_after");
	const bool carried_after = lua_equal(L, -1, -2);
	lua_pop(L, 2);
	if (!dropped || !committed || !removed || !same_id || !same_actor || !carried_after) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "transfer is not an eligible committed removal");
		return 2;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_clear_resident_fields");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_createtable(L, 1, 0);
	lua_pushliteral(L, "transfer");
	lua_rawseti(L, -2, 1);
	if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "could not save transfer acknowledgement");
		return 2;
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_reconcile_dropped_transfer(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING)
		return pushFailure(L, "invalid actor");
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_resident");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushFailure(L, "no dropped-item transfer");
	}
	const int resident = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushFailure(L, "no dropped-item transfer");
	}
	const int transfer = lua_gettop(L);
	lua_getfield(L, transfer, "kind");
	const bool dropped = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "dropped";
	lua_pop(L, 1);
	if (!dropped) {
		lua_settop(L, base);
		return pushFailure(L, "no dropped-item transfer");
	}
	lua_getfield(L, transfer, "actor");
	const bool actor_matches = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 3);
	lua_pop(L, 1);
	if (!actor_matches) {
		lua_settop(L, base);
		return pushFailure(L, "invalid actor");
	}
	if (lua_isnil(L, 4)) {
		lua_settop(L, base);
		return pushFailure(L, "source unavailable or changed");
	}
	if (!callObjectMethod(L, 4, "get_luaentity", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushFailure(L, "source unavailable or changed");
	}
	const int entity = lua_gettop(L);
	if (!callObjectMethod(L, 4, "get_pos", 1) || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushFailure(L, "source unavailable or changed");
	}
	const int position = lua_gettop(L);
	if (!callObjectMethod(L, 4, "get_guid", 1)) {
		lua_settop(L, base);
		return pushFailure(L, "source unavailable or changed");
	}
	const int guid = lua_gettop(L);
	lua_getfield(L, entity, "name");
	const bool valid_entity = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "__builtin:item";
	lua_pop(L, 1);
	lua_getfield(L, transfer, "guid");
	const bool same_guid = lua_rawequal(L, -1, guid) != 0;
	lua_pop(L, 1);
	if (!valid_entity || !same_guid) {
		lua_settop(L, base);
		return pushFailure(L, "source unavailable or changed");
	}
	lua_Number x = 0;
	lua_Number y = 0;
	lua_Number z = 0;
	if (!readCoordinate(L, position, "x", &x) || !readCoordinate(L, position, "y", &y) ||
			!readCoordinate(L, position, "z", &z)) {
		lua_settop(L, base);
		return pushFailure(L, "item outside node API range");
	}
	pushPosition(L, std::floor(x + 0.5), std::floor(y + 0.5), std::floor(z + 0.5));
	const int item_node = lua_gettop(L);
	if (!safeNodePosition(L, lua_upvalueindex(1), item_node)) {
		lua_settop(L, base);
		return pushFailure(L, "item outside node API range");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return pushFailure(L, "item protected");
	}
	lua_pushvalue(L, item_node);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushFailure(L, "item protected");
	}
	lua_pop(L, 1);
	lua_getfield(L, entity, "itemstring");
	const int current = lua_gettop(L);
	lua_getfield(L, resident, "carried");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	const int carried = lua_gettop(L);
	const bool carried_empty =
			lua_type(L, carried) == LUA_TSTRING && lua_objlen(L, carried) == 0;
	lua_getfield(L, transfer, "phase");
	const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "prepared";
	lua_pop(L, 1);
	lua_getfield(L, transfer, "before");
	const bool before_matches = lua_rawequal(L, current, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, transfer, "carried_before");
	const bool carried_before =
			carried_empty ? lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0
						  : lua_rawequal(L, carried, -1) != 0;
	lua_pop(L, 1);
	if (prepared && before_matches && carried_before) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_clear_job_fields");
		lua_remove(L, -2);
		lua_pushvalue(L, 1);
		lua_getfield(L, transfer, "job_id");
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "resident");
		lua_rawseti(L, -2, 1);
		if (lua_pcall(L, 3, 0, 0) != 0) {
			lua_settop(L, base);
			return pushFailure(L, "could not save aborted transfer");
		}
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_clear_resident_fields");
		lua_remove(L, -2);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_createtable(L, 1, 0);
		lua_pushliteral(L, "transfer");
		lua_rawseti(L, -2, 1);
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return pushFailure(L, "could not save aborted transfer");
		}
		lua_settop(L, base);
		lua_pushliteral(L, "aborted");
		return 1;
	}
	lua_getfield(L, transfer, "after");
	const bool after_matches = lua_rawequal(L, current, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, transfer, "carried_after");
	const bool carried_after_matches = lua_rawequal(L, carried, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, transfer, "phase");
	const bool committed = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "committed";
	lua_pop(L, 1);
	if (after_matches &&
			((prepared && carried_before) || (committed && carried_after_matches))) {
		lua_pushvalue(L, -1);
		lua_setfield(L, resident, "carried");
		lua_pushliteral(L, "committed");
		lua_setfield(L, transfer, "phase");
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_village_store_set_resident_fields");
		lua_remove(L, -2);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_createtable(L, 0, 2);
		lua_getfield(L, transfer, "carried_after");
		lua_setfield(L, -2, "carried");
		lua_pushvalue(L, transfer);
		lua_setfield(L, -2, "transfer");
		if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return pushFailure(L, "could not save reconciled dropped-item transfer");
		}
		lua_pop(L, 1);
		if (lua_toboolean(L, 5)) {
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "native_village_store_clear_resident_fields");
			lua_remove(L, -2);
			lua_pushvalue(L, 1);
			lua_pushvalue(L, 2);
			lua_createtable(L, 1, 0);
			lua_pushliteral(L, "transfer");
			lua_rawseti(L, -2, 1);
			if (lua_pcall(L, 3, 1, 0) != 0 || !lua_toboolean(L, -1)) {
				lua_settop(L, base);
				return pushFailure(L, "could not acknowledge dropped-item transfer");
			}
		}
		lua_settop(L, base);
		lua_pushliteral(L, "committed");
		return 1;
	}
	lua_settop(L, base);
	return pushFailure(L, "transfer conflict");
}
