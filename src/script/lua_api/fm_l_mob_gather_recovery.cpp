// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <initializer_list>
#include <string_view>

namespace
{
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

bool callObjectMethod(lua_State *L, int object, const char *method, int results)
{
	object = object > 0 || object <= LUA_REGISTRYINDEX ? object
													   : lua_gettop(L) + object + 1;
	lua_getfield(L, object, method);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, object);
	return lua_pcall(L, 1, results, 0) == 0;
}

int pushPickupFailure(lua_State *L, const char *reason)
{
	lua_pushboolean(L, false);
	lua_pushstring(L, reason);
	return 2;
}
} // namespace

int ModApiFmMob::l_native_mob_recover_gather_harvest(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 3) != LUA_TSTRING)
		return pushPickupFailure(L, "invalid actor");
	const int base = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(2), "load");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "could not load village");
	}
	lua_pushvalue(L, 1);
	if (lua_pcall(L, 1, 2, 0) != 0) {
		lua_settop(L, base);
		return pushPickupFailure(L, "could not load village");
	}
	if (!lua_istable(L, -2)) {
		const bool has_error = !lua_isnil(L, -1);
		if (has_error) {
			lua_pushboolean(L, false);
			lua_insert(L, -2);
			return 2;
		}
		lua_settop(L, base);
		return pushPickupFailure(L, "unknown village");
	}
	const int village = lua_gettop(L) - 1;
	lua_getfield(L, village, "jobs");
	const int jobs = lua_gettop(L);
	int job = 0;
	if (lua_istable(L, jobs)) {
		const std::size_t count = lua_objlen(L, jobs);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "id");
				const bool matches = lua_rawequal(L, -1, 2) != 0;
				lua_pop(L, 1);
				if (matches) {
					job = lua_gettop(L);
					break;
				}
			}
			lua_pop(L, 1);
		}
	}
	if (!job) {
		lua_settop(L, base);
		return pushPickupFailure(L, "no prepared harvest");
	}
	lua_getfield(L, job, "kind");
	const bool gather = lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "gather";
	lua_pop(L, 1);
	lua_getfield(L, job, "harvest_phase");
	const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "prepared";
	lua_pop(L, 1);
	if (!gather || !prepared) {
		lua_settop(L, base);
		return pushPickupFailure(L, "no prepared harvest");
	}
	lua_getfield(L, job, "actor");
	const bool actor_matches = lua_rawequal(L, -1, 3) != 0;
	lua_pop(L, 1);
	if (!actor_matches) {
		lua_settop(L, base);
		return pushPickupFailure(L, "invalid actor");
	}
	lua_getfield(L, job, "area_id");
	const int area_id = lua_gettop(L);
	lua_getfield(L, village, "resource_areas");
	const int areas = lua_gettop(L);
	int area = 0;
	if (lua_istable(L, areas)) {
		for (std::size_t index = 1, count = lua_objlen(L, areas); index <= count;
				++index) {
			lua_rawgeti(L, areas, static_cast<lua_Integer>(index));
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "id");
				const bool id_matches = lua_rawequal(L, -1, area_id) != 0;
				lua_pop(L, 1);
				lua_getfield(L, -1, "actor");
				const bool area_actor_matches = lua_rawequal(L, -1, 3) != 0;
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
	lua_getfield(L, job, "work_pos");
	const int work = lua_gettop(L);
	if (!lua_istable(L, work) || !safeNodePosition(L, lua_upvalueindex(1), work)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "worksite outside node API range");
	}
	lua_getfield(L, area, "min");
	const int minimum = lua_gettop(L);
	lua_getfield(L, area, "max");
	const int maximum = lua_gettop(L);
	if (!lua_istable(L, minimum) || !lua_istable(L, maximum)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "resource area changed");
	}
	for (const char *axis : {"x", "y", "z"}) {
		lua_Number work_value = 0, min_value = 0, max_value = 0;
		if (!readCoordinate(L, work, axis, &work_value) ||
				!readCoordinate(L, minimum, axis, &min_value) ||
				!readCoordinate(L, maximum, axis, &max_value) || work_value < min_value ||
				work_value > max_value) {
			lua_settop(L, base);
			return pushPickupFailure(L, "work outside resource area");
		}
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_node_or_nil");
	lua_remove(L, -2);
	lua_pushvalue(L, work);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "worksite unavailable");
	}
	const int node = lua_gettop(L);
	lua_getfield(L, node, "name");
	const bool ignored = lua_type(L, -1) == LUA_TSTRING &&
						 std::string_view(lua_tostring(L, -1)) == "ignore";
	lua_pop(L, 1);
	if (ignored) {
		lua_settop(L, base);
		return pushPickupFailure(L, "worksite unavailable");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "is_protected");
	lua_remove(L, -2);
	lua_pushvalue(L, work);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "worksite protected");
	}
	lua_pop(L, 1);
	lua_getfield(L, job, "expected");
	const int expected = lua_gettop(L);
	if (!lua_istable(L, expected)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "expected resource state is unavailable");
	}
	lua_getfield(L, expected, "name");
	const int expected_name = lua_gettop(L);
	lua_getfield(L, expected, "param2");
	const int expected_param2 = lua_gettop(L);
	lua_getfield(L, node, "name");
	const bool same_name = lua_rawequal(L, -1, expected_name) != 0;
	lua_pop(L, 1);
	lua_getfield(L, node, "param2");
	const lua_Number node_param2 =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	const bool unchanged = same_name && lua_type(L, expected_param2) == LUA_TNUMBER &&
						   node_param2 == lua_tonumber(L, expected_param2);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_objects_inside_radius");
	lua_remove(L, -2);
	lua_pushvalue(L, work);
	lua_pushnumber(L, 2.5);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return pushPickupFailure(L, "could not inspect nearby objects");
	}
	const int objects = lua_gettop(L);
	const std::size_t object_count = lua_objlen(L, objects);
	if (object_count > 64) {
		lua_settop(L, base);
		return pushPickupFailure(L, "too many nearby objects");
	}
	lua_getfield(L, job, "drop_name");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, expected, "name");
	}
	const int expected_drop = lua_gettop(L);
	const bool retry = lua_type(L, 4) == LUA_TSTRING &&
					   std::string_view(lua_tostring(L, 4)) == "retry";
	const bool accept = lua_type(L, 4) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, 4)) == "accept";
	if (retry) {
		if (!unchanged) {
			lua_settop(L, base);
			return pushPickupFailure(L, "resource changed");
		}
		for (std::size_t index = 1; index <= object_count; ++index) {
			lua_rawgeti(L, objects, static_cast<lua_Integer>(index));
			const int object = lua_gettop(L);
			if (callObjectMethod(L, object, "get_luaentity", 1) && lua_istable(L, -1)) {
				const int entity = lua_gettop(L);
				lua_getfield(L, entity, "name");
				const bool item =
						lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "__builtin:item";
				lua_pop(L, 1);
				if (item) {
					lua_getglobal(L, "ItemStack");
					lua_getfield(L, entity, "itemstring");
					if (lua_isfunction(L, -2)) {
						lua_call(L, 1, 1);
						const int stack = lua_gettop(L);
						if (callObjectMethod(L, stack, "get_name", 1) &&
								lua_rawequal(L, -1, expected_drop)) {
							lua_settop(L, base);
							return pushPickupFailure(L,
									"matching drop nearby; inspect it before retrying");
						}
					}
				}
			}
			lua_settop(L, object);
		}
	} else if (accept) {
		if (unchanged) {
			lua_settop(L, base);
			return pushPickupFailure(L, "resource still present");
		}
		if (lua_type(L, 5) != LUA_TSTRING || lua_objlen(L, 5) == 0 ||
				lua_objlen(L, 5) > 128) {
			lua_settop(L, base);
			return pushPickupFailure(L, "invalid source guid");
		}
		int found = 0;
		for (std::size_t index = 1; index <= object_count; ++index) {
			lua_rawgeti(L, objects, static_cast<lua_Integer>(index));
			const int object = lua_gettop(L);
			if (callObjectMethod(L, object, "get_guid", 1) && lua_rawequal(L, -1, 5)) {
				lua_pop(L, 1);
				found = object;
				break;
			}
			lua_settop(L, object - 1);
		}
		if (!found || !callObjectMethod(L, found, "get_luaentity", 1) ||
				!lua_istable(L, -1)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "matching source unavailable");
		}
		const int source_entity = lua_gettop(L);
		lua_getfield(L, source_entity, "name");
		const bool source_is_item =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "__builtin:item";
		lua_pop(L, 1);
		lua_getglobal(L, "ItemStack");
		lua_getfield(L, source_entity, "itemstring");
		if (lua_isfunction(L, -2))
			lua_call(L, 1, 1);
		else
			lua_pushnil(L);
		const int stack = lua_gettop(L);
		if (!source_is_item || !callObjectMethod(L, stack, "get_name", 1) ||
				!lua_rawequal(L, -1, expected_drop)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "matching source unavailable");
		}
		lua_pop(L, 1);
		if (!callObjectMethod(L, found, "get_pos", 1) || !lua_istable(L, -1)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "matching source unavailable");
		}
		const int source_position = lua_gettop(L);
		if (!safeNodePosition(L, lua_upvalueindex(1), source_position)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "source unavailable");
		}
		lua_Number source_x = 0, source_y = 0, source_z = 0;
		if (!readCoordinate(L, source_position, "x", &source_x) ||
				!readCoordinate(L, source_position, "y", &source_y) ||
				!readCoordinate(L, source_position, "z", &source_z)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "source unavailable");
		}
		const lua_Number rounded[] = {std::floor(source_x + 0.5),
				std::floor(source_y + 0.5), std::floor(source_z + 0.5)};
		for (int axis = 0; axis < 3; ++axis) {
			lua_Number min_value = 0, max_value = 0;
			const char *field = axis == 0 ? "x" : axis == 1 ? "y" : "z";
			if (!readCoordinate(L, minimum, field, &min_value) ||
					!readCoordinate(L, maximum, field, &max_value) ||
					rounded[axis] < min_value || rounded[axis] > max_value) {
				lua_settop(L, base);
				return pushPickupFailure(L, "source outside resource area");
			}
		}
		pushPosition(L, rounded[0], rounded[1], rounded[2]);
		const int source_node = lua_gettop(L);
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "is_protected");
		lua_remove(L, -2);
		lua_pushvalue(L, source_node);
		lua_pushvalue(L, 3);
		if (lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1)) {
			lua_settop(L, base);
			return pushPickupFailure(L, "source protected");
		}
		lua_pop(L, 1);
	} else {
		lua_settop(L, base);
		return pushPickupFailure(L, "invalid recovery action");
	}
	const int snapshot = lua_gettop(L) + 1;
	lua_newtable(L);
	for (const char *field :
			{"harvest_phase", "harvest_resident", "resident", "source_guid"}) {
		lua_getfield(L, job, field);
		lua_setfield(L, snapshot, field);
	}
	if (retry) {
		for (const char *field : {"harvest_phase", "harvest_resident", "resident"}) {
			lua_pushnil(L);
			lua_setfield(L, job, field);
		}
	} else {
		lua_pushliteral(L, "harvested");
		lua_setfield(L, job, "harvest_phase");
		lua_pushvalue(L, 5);
		lua_setfield(L, job, "source_guid");
	}
	int retirement = 0;
	int retirement_index = 0;
	int previous_removed = 0;
	if (accept) {
		lua_getfield(L, job, "managed_adapter");
		const bool perimeter =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "perimeter_dismantle";
		lua_pop(L, 1);
		if (perimeter) {
			lua_getfield(L, village, "perimeter_loops");
			const int loops = lua_gettop(L);
			if (!lua_istable(L, loops)) {
				for (const char *field : {"harvest_phase", "harvest_resident", "resident",
							 "source_guid"}) {
					lua_getfield(L, snapshot, field);
					lua_setfield(L, job, field);
				}
				lua_settop(L, base);
				return pushPickupFailure(L, "perimeter retirement journal changed");
			}
			lua_getglobal(L, "tostring");
			lua_getfield(L, job, "perimeter_retire_loop");
			lua_call(L, 1, 1);
			lua_gettable(L, loops);
			const int loop = lua_gettop(L);
			if (lua_istable(L, loop)) {
				lua_getfield(L, loop, "retirement");
				retirement = lua_istable(L, -1) ? lua_gettop(L) : 0;
			} else {
				lua_pushnil(L);
			}
			lua_getfield(L, job, "perimeter_retire_index");
			retirement_index = lua_gettop(L);
			if (!retirement) {
				for (const char *field : {"harvest_phase", "harvest_resident", "resident",
							 "source_guid"}) {
					lua_getfield(L, snapshot, field);
					lua_setfield(L, job, field);
				}
				lua_settop(L, base);
				return pushPickupFailure(L, "perimeter retirement journal changed");
			}
			lua_getfield(L, retirement, "phase");
			const bool valid_phase =
					lua_type(L, -1) == LUA_TSTRING &&
					(std::string_view(lua_tostring(L, -1)) == "removing" ||
							std::string_view(lua_tostring(L, -1)) == "rollback");
			lua_pop(L, 1);
			lua_getfield(L, retirement, "next_index");
			const bool index_matches = lua_rawequal(L, -1, retirement_index) != 0;
			lua_pop(L, 1);
			if (!valid_phase || !index_matches) {
				for (const char *field : {"harvest_phase", "harvest_resident", "resident",
							 "source_guid"}) {
					lua_getfield(L, snapshot, field);
					lua_setfield(L, job, field);
				}
				lua_settop(L, base);
				return pushPickupFailure(L, "perimeter retirement journal changed");
			}
			lua_getfield(L, retirement, "removed");
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				lua_newtable(L);
				lua_pushvalue(L, -1);
				lua_setfield(L, retirement, "removed");
			}
			const int removed = lua_gettop(L);
			lua_pushvalue(L, retirement_index);
			lua_gettable(L, removed);
			previous_removed = lua_gettop(L);
			lua_pushvalue(L, retirement_index);
			lua_pushboolean(L, true);
			lua_settable(L, removed);
		}
	}
	auto rollback = [&]() {
		for (const char *field :
				{"harvest_phase", "harvest_resident", "resident", "source_guid"}) {
			lua_getfield(L, snapshot, field);
			lua_setfield(L, job, field);
		}
		if (retirement && retirement_index && previous_removed) {
			lua_getfield(L, retirement, "removed");
			if (lua_istable(L, -1)) {
				lua_pushvalue(L, retirement_index);
				lua_pushvalue(L, previous_removed);
				lua_settable(L, -3);
			}
			lua_pop(L, 1);
		}
	};
	lua_getfield(L, lua_upvalueindex(2), "save");
	if (!lua_isfunction(L, -1)) {
		rollback();
		lua_settop(L, base);
		return pushPickupFailure(L, "could not save harvest recovery");
	}
	lua_pushvalue(L, village);
	if (lua_pcall(L, 1, 1, 0) != 0 || !lua_toboolean(L, -1)) {
		rollback();
		lua_settop(L, base);
		return pushPickupFailure(L, "could not save harvest recovery");
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}
