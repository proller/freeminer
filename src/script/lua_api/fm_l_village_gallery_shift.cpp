// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
using namespace FmVillageLua;

bool nearPosition(lua_State *L, int first, int second)
{
	double ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
	if (!readPosition(L, first, &ax, &ay, &az) || !readPosition(L, second, &bx, &by, &bz))
		return false;
	const double dx = ax - bx;
	const double dy = ay - by;
	const double dz = az - bz;
	return dx * dx + dy * dy + dz * dz <= 4.0;
}

std::string nodeName(lua_State *L, int node)
{
	node = absoluteIndex(L, node);
	if (!lua_istable(L, node))
		return std::string();
	return stringField(L, node, "name");
}

bool pushOreDrop(lua_State *L, int api, const std::string &name)
{
	api = absoluteIndex(L, api);
	lua_getfield(L, api, "gallery_ore_drops");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name.c_str());
	lua_remove(L, -2);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}

bool truthyLuaValue(lua_State *L, int index)
{
	return lua_toboolean(L, index) != 0;
}

bool luaStringEmptyOrNil(lua_State *L, int value)
{
	value = absoluteIndex(L, value);
	return lua_isnil(L, value) ||
		   (lua_type(L, value) == LUA_TBOOLEAN && !lua_toboolean(L, value)) ||
		   (lua_type(L, value) == LUA_TSTRING && lua_objlen(L, value) == 0);
}

int galleryShiftCutPreview(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	const int plan = 1;
	double column = 0, length = 0;
	double start_x = 0, start_y = 0, start_z = 0;
	double direction_x = 0, direction_z = 0;
	if (!numberField(L, plan, "column", &column) ||
			!numberField(L, plan, "length", &length) ||
			!numberField(L, plan, "direction_x", &direction_x) ||
			!numberField(L, plan, "direction_z", &direction_z)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, plan, "start");
	if (!readPosition(L, -1, &start_x, &start_y, &start_z)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pop(L, 1);
	const std::string phase_name = stringField(L, plan, "phase");
	lua_createtable(L, 0, 0);
	const int cuts = absoluteIndex(L, -1);
	const double last_offset = std::min(length, column + 8);
	for (double offset = column; offset <= last_offset; offset += 1.0) {
		const char *phases[2];
		int phase_count = 0;
		if (offset != column) {
			phases[0] = "lower";
			phases[1] = "upper";
			phase_count = 2;
		} else if (phase_name == "lower") {
			phases[0] = "lower";
			phases[1] = "upper";
			phase_count = 2;
		} else {
			phases[0] = "upper";
			phase_count = 1;
		}
		for (int phase_index = 0; phase_index < phase_count; ++phase_index) {
			const bool upper = std::string(phases[phase_index]) == "upper";
			const double y = start_y + (upper ? 2.0 : 1.0);
			pushPosition(
					L, start_x + offset * direction_x, y, start_z + offset * direction_z);
			const int work = absoluteIndex(L, -1);
			callCore(L, "get_node_or_nil", {work}, 1);
			if (!lua_toboolean(L, -1)) {
				lua_pushnil(L);
				return 1;
			}
			const std::string name = nodeName(L, -1);
			lua_pop(L, 1);
			if (name == "ignore") {
				lua_pushnil(L);
				return 1;
			}
			if (name != "air") {
				bool has_drop = false;
				if (name == "default:stone") {
					lua_pushliteral(L, "default:cobble");
					has_drop = true;
				} else if (pushOreDrop(L, api, name)) {
					has_drop = true;
				}
				if (!has_drop) {
					lua_pushvalue(L, cuts);
					return 1;
				}
				const int drop = absoluteIndex(L, -1);
				lua_createtable(L, 0, 3);
				const int cut = absoluteIndex(L, -1);
				setStringField(L, cut, "node", name);
				lua_pushvalue(L, drop);
				lua_setfield(L, cut, "drop");
				setNumberField(L, cut, "count", 1);
				rawArrayAppend(L, cuts, cut);
				lua_pop(L, 2); // drop and cut
				if (static_cast<int>(lua_objlen(L, cuts)) >= 8) {
					lua_pushvalue(L, cuts);
					return 1;
				}
			}
		}
	}
	lua_pushvalue(L, cuts);
	return 1;
}

int evaluateGalleryShift(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (!hasCoreFunction(L, "native_village_plan_mine_shift") || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const int village = 1;
	const int plan = 2;
	const int worker = 3;
	lua_getfield(L, worker, "object");
	if (!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int object = absoluteIndex(L, -1);
	lua_getfield(L, village, "residents");
	const bool residents_table = lua_istable(L, -1) != 0;
	const int residents = residents_table ? absoluteIndex(L, -1) : 0;
	lua_getfield(L, worker, "resident");
	const int resident_id = absoluteIndex(L, -1);
	int resident = 0;
	if (residents_table) {
		lua_pushvalue(L, resident_id);
		lua_gettable(L, residents);
		if (lua_toboolean(L, -1))
			resident = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (!resident) {
		lua_pushnil(L);
		lua_pushliteral(L, "resident record is unavailable");
		return 2;
	}

	callApi(L, api, "gallery_shift_cut_preview", {plan}, 1);
	if (!lua_istable(L, -1) || lua_objlen(L, -1) == 0) {
		lua_pushnil(L);
		lua_pushliteral(L, "loaded gallery shift is unavailable");
		return 2;
	}
	const int cuts = absoluteIndex(L, -1);

	if (!callMethod(L, object, "get_pos", {}, 1))
		lua_pushnil(L);
	const int position = absoluteIndex(L, -1);

	callApi(L, api, "gallery_plan_return_position", {village, plan}, 1);
	const int entry = absoluteIndex(L, -1);
	const bool at_entrance = nearPosition(L, position, entry);

	lua_createtable(L, 0, 0);
	const int stock = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int locks = absoluteIndex(L, -1);
	if (at_entrance && hasApiFunction(L, api, "get_stockpile") &&
			hasApiFunction(L, api, "get_stockpile_slot_locks")) {
		lua_getfield(L, village, "id");
		const int village_id = absoluteIndex(L, -1);
		lua_getfield(L, plan, "actor");
		const int actor = absoluteIndex(L, -1);
		callApi(L, api, "get_stockpile", {village_id, actor}, 1);
		const int returned_stock = absoluteIndex(L, -1);
		callApi(L, api, "get_stockpile_slot_locks", {village_id, actor}, 1);
		const int returned_locks = absoluteIndex(L, -1);
		if (!truthyLuaValue(L, returned_stock) || !truthyLuaValue(L, returned_locks)) {
			lua_pushnil(L);
			lua_pushliteral(L, "shift stockpile is unavailable");
			return 2;
		}
		lua_pushvalue(L, returned_stock);
		lua_replace(L, stock);
		lua_pushvalue(L, returned_locks);
		lua_replace(L, locks);
	}

	lua_createtable(L, 0, 9);
	const int snapshot = absoluteIndex(L, -1);
	lua_getfield(L, resident, "inventory");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	lua_setfield(L, snapshot, "inventory");
	lua_pushvalue(L, stock);
	lua_setfield(L, snapshot, "stock");
	lua_pushvalue(L, locks);
	lua_setfield(L, snapshot, "locks");
	setBoolField(L, snapshot, "at_entrance", at_entrance);
	setBoolField(L, snapshot, "route_valid", true);
	setBoolField(L, snapshot, "return_route_valid", true);
	setBoolField(L, snapshot, "light_valid", true);
	lua_pushvalue(L, cuts);
	lua_setfield(L, snapshot, "cuts");
	bool transaction_pending = false;
	for (const char *field : {"transfer", "survival_meal"}) {
		lua_getfield(L, resident, field);
		if (!lua_isnil(L, -1))
			transaction_pending = true;
		lua_pop(L, 1);
	}
	lua_getfield(L, resident, "carried");
	if (!luaStringEmptyOrNil(L, -1))
		transaction_pending = true;
	lua_pop(L, 1);
	setBoolField(L, snapshot, "transaction_pending", transaction_pending);

	pushCoreFunction(L, "native_village_plan_mine_shift");
	lua_pushvalue(L, object);
	lua_pushvalue(L, snapshot);
	const bool ok = lua_pcall(L, 2, 2, 0) == 0;
	if (!ok) {
		const std::string error = luaValueString(L, -1);
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	const int detail = absoluteIndex(L, -1);
	const int decision = absoluteIndex(L, -2);
	if (!lua_istable(L, decision)) {
		const std::string message =
				truthyLuaValue(L, detail) ? luaValueString(L, detail)
										  : std::string("native shift budget is invalid");
		lua_pushnil(L);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	}
	const std::string action = stringField(L, decision, "action");
	lua_getfield(L, decision, "reason");
	const bool valid_reason = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 1);
	double admitted_cuts = 0;
	const bool valid_cuts = numberField(L, decision, "admitted_cuts", &admitted_cuts) &&
							isIntegerInRange(admitted_cuts, 0, 8);
	lua_getfield(L, decision, "deficits");
	const bool valid_deficits = lua_istable(L, -1) != 0;
	lua_pop(L, 1);
	if (!containsString({"work", "resupply", "return", "evacuate", "blocked"}, action) ||
			!valid_reason || !valid_cuts || !valid_deficits) {
		lua_pushnil(L);
		lua_pushliteral(L, "native shift budget returned malformed advice");
		return 2;
	}
	lua_pushvalue(L, resident_id);
	lua_setfield(L, decision, "resident_id");
	lua_pushvalue(L, worker);
	lua_setfield(L, decision, "worker");
	lua_pushvalue(L, decision);
	return 1;
}

int galleryShiftWorkerAvailable(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int village_id = 1;
	if (!lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int worker = 2;
	lua_getfield(L, worker, "object");
	if (!lua_toboolean(L, -1) || boolField(L, worker, "travel") ||
			boolField(L, worker, "gallery_retreat")) {
		lua_pushnil(L);
		return 1;
	}
	if (!hasApiFunction(L, api, "get")) {
		lua_pushnil(L);
		return 1;
	}
	callApi(L, api, "get", {village_id}, 1);
	const int village = absoluteIndex(L, -1);
	if (!lua_toboolean(L, village)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, village, "residents");
	const bool residents_table = lua_istable(L, -1) != 0;
	const int residents = residents_table ? absoluteIndex(L, -1) : 0;
	lua_getfield(L, worker, "resident");
	const int resident_id = absoluteIndex(L, -1);
	int resident = 0;
	if (residents_table) {
		lua_pushvalue(L, resident_id);
		lua_gettable(L, residents);
		if (lua_toboolean(L, -1))
			resident = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (!resident || boolField(L, resident, "transfer") ||
			boolField(L, resident, "survival_meal") ||
			boolField(L, resident, "gallery_retreat")) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, resident, "carried");
	const bool carried_empty = luaStringEmptyOrNil(L, -1);
	lua_pop(L, 1);
	if (!carried_empty) {
		lua_pushnil(L);
		return 1;
	}
	if (hasApiFunction(L, api, "is_resident_busy")) {
		callApi(L, api, "is_resident_busy", {village_id, resident_id}, 1);
		const bool busy = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (busy) {
			lua_pushnil(L);
			return 1;
		}
	}
	lua_pushvalue(L, resident);
	return 1;
}

int galleryShiftResupply(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	const int village_id = 1;
	const int resident_id = 2;
	const int actor = 4;
	const bool cargo_reason = lua_type(L, 3) == LUA_TSTRING &&
							  std::string(lua_tostring(L, 3)) == "cargo_capacity";
	if (cargo_reason && hasApiFunction(L, api, "queue_delivery")) {
		lua_getfield(L, api, "queue_delivery");
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_pushvalue(L, actor);
		lua_pushnil(L);
		lua_pushboolean(L, 1);
		lua_call(L, 5, 1);
		if (lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushliteral(L, "delivery");
		}
		return 1;
	}
	if (hasApiFunction(L, api, "plan_mining_supplies")) {
		callApi(L, api, "plan_mining_supplies", {village_id}, 1);
		return 1;
	}
	lua_pushnil(L);
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_gallery_shift_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	struct Method
	{
		const char *name;
		lua_CFunction function;
	};
	static constexpr Method methods[] = {
			{"gallery_shift_cut_preview", galleryShiftCutPreview},
			{"evaluate_gallery_shift", evaluateGalleryShift},
			{"gallery_shift_worker_available", galleryShiftWorkerAvailable},
			{"gallery_shift_resupply", galleryShiftResupply},
	};
	for (const Method &method : methods) {
		lua_pushvalue(L, api);
		lua_pushcclosure(L, method.function, 1);
		lua_setfield(L, api, method.name);
	}
	return 0;
}
