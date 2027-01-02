// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <string>

namespace
{
using namespace FmVillageLua;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

void pushFields(lua_State *L, std::initializer_list<const char *> names)
{
	lua_createtable(L, static_cast<int>(names.size()), 0);
	int index = 1;
	for (const char *name : names) {
		lua_pushstring(L, name);
		lua_rawseti(L, -2, index++);
	}
}

bool isWheatNodeName(const std::string &name)
{
	if (name == "farming:seed_wheat")
		return true;
	static const char prefix[] = "farming:wheat_";
	const std::size_t prefix_len = sizeof(prefix) - 1;
	return name.size() == prefix_len + 1 && name.compare(0, prefix_len, prefix) == 0 &&
		   name.back() >= '1' && name.back() <= '8';
}

bool emptyOrNilString(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_isnil(L, index))
		return true;
	if (lua_type(L, index) == LUA_TBOOLEAN && !lua_toboolean(L, index))
		return true;
	return lua_type(L, index) == LUA_TSTRING && lua_objlen(L, index) == 0;
}

bool luaExpireLeased(lua_State *L, int helpers, int village_id, int job_id)
{
	callApiResults(L, helpers, "expire", {village_id}, 1);
	const int entries = absoluteIndex(L, -1);
	if (!lua_istable(L, entries)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, job_id);
	lua_gettable(L, entries);
	const bool leased = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	return leased;
}

int pushBoolFailure(lua_State *L, bool ok, const char *message)
{
	lua_pushboolean(L, ok ? 1 : 0);
	if (!ok)
		lua_pushstring(L, message);
	return ok ? 1 : 2;
}

bool pushItemStack(lua_State *L, int value)
{
	value = absoluteIndex(L, value);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	lua_pushvalue(L, value);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

std::string itemStackGetName(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "get_name", {}, 1))
		lua_pushnil(L);
	const std::string name = luaValueString(L, -1);
	lua_pop(L, 1);
	return name;
}

double itemStackGetCount(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "get_count", {}, 1))
		lua_pushnil(L);
	const double count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	return count;
}

bool itemStackIsEmpty(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "is_empty", {}, 1))
		lua_pushboolean(L, 1);
	const bool empty = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return empty;
}

std::string itemStackToString(lua_State *L, int stack)
{
	if (!callMethod(L, stack, "to_string", {}, 1))
		lua_pushnil(L);
	const std::string text = luaValueString(L, -1);
	lua_pop(L, 1);
	return text;
}

bool pushJobFields(lua_State *L, int village_id, int job_id,
		std::initializer_list<const char *> names)
{
	pushFields(L, names);
	const int fields = absoluteIndex(L, -1);
	callCoreResults(
			L, "native_village_store_job_fields", {village_id, job_id, fields}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

bool pushResidentCarry(lua_State *L, int village_id, int resident_id)
{
	callCoreResults(
			L, "native_village_store_resident_carry", {village_id, resident_id}, 1);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool fieldEquals(lua_State *L, int table, const char *name, int value)
{
	lua_getfield(L, table, name);
	const bool equal = luaValuesEqual(L, -1, value);
	lua_pop(L, 1);
	return equal;
}

bool fieldEqualsField(lua_State *L, int first, const char *first_name, int second,
		const char *second_name)
{
	lua_getfield(L, first, first_name);
	lua_getfield(L, second, second_name);
	const bool equal = luaValuesEqual(L, -1, -2);
	lua_pop(L, 2);
	return equal;
}

int queueWheatPlant(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int helpers = lua_upvalueindex(2);
	const int village_id = 1;
	const int area_id = 2;
	const int soil = 3;
	const int standing = 4;
	const int planned = 5;
	const int resident_id = 6;
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	callApiResults(L, api, "inspect_default_wheat_plant_site",
			{village_id, area_id, soil, standing}, 2);
	const int site_err = absoluteIndex(L, -1);
	const int site = absoluteIndex(L, -2);
	if (!lua_toboolean(L, site)) {
		lua_pushnil(L);
		lua_pushvalue(L, site_err);
		return 2;
	}
	callApiResults(L, helpers, "position", {standing}, 1);
	const int target = absoluteIndex(L, -1);
	callApiResults(L, helpers, "position", {soil}, 1);
	const int work_pos = absoluteIndex(L, -1);
	lua_createtable(L, 0, 12);
	const int job = absoluteIndex(L, -1);
	setStringField(L, job, "kind", "plant_wheat");
	setStringField(L, job, "role", "farmer");
	const bool planned_value = lua_toboolean(L, planned) != 0;
	setNumberField(L, job, "priority", planned_value ? 95 : 50);
	lua_pushvalue(L, target);
	lua_setfield(L, job, "target");
	lua_pushvalue(L, work_pos);
	lua_setfield(L, job, "work_pos");
	lua_pushvalue(L, area_id);
	lua_setfield(L, job, "area_id");
	lua_createtable(L, 0, 2);
	const int expected = absoluteIndex(L, -1);
	setStringField(L, expected, "name", "farming:soil_wet");
	lua_getfield(L, site, "soil_param2");
	lua_setfield(L, expected, "param2");
	lua_setfield(L, job, "expected");
	lua_getfield(L, site, "actor");
	lua_setfield(L, job, "actor");
	setNumberField(L, job, "reach", 1);
	const bool strict_planned =
			lua_type(L, planned) == LUA_TBOOLEAN && lua_toboolean(L, planned);
	setBoolField(L, job, "planned", strict_planned);
	lua_pushvalue(L, resident_id);
	lua_setfield(L, job, "resident");

	lua_pushliteral(L, "work_pos");
	const int key_name = absoluteIndex(L, -1);
	lua_pushvalue(L, work_pos);
	callCoreResults(L, "native_village_store_append_job_unique",
			{village_id, job, key_name, -1}, 2);
	const int err = absoluteIndex(L, -1);
	const int id = absoluteIndex(L, -2);
	if (!lua_toboolean(L, id)) {
		lua_pushnil(L);
		if (lua_toboolean(L, err))
			lua_pushvalue(L, err);
		else
			lua_pushliteral(L, "job limit reached");
		return 2;
	}
	lua_pushvalue(L, id);
	return 1;
}

int checkWheatPlantJobImpl(
		lua_State *L, int api, int village_id, int resident_id, int job_id, int token)
{
	callApiResults(L, api, "has_job_lease", {village_id, resident_id, job_id, token}, 1);
	const bool leased = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!leased) {
		lua_pushnil(L);
		lua_pushliteral(L, "lease not held");
		return 2;
	}
	pushJobFields(L, village_id, job_id,
			{"kind", "area_id", "work_pos", "target", "actor", "expected",
					"gallery_plan_id"});
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !stringFieldEquals(L, job, "kind", "plant_wheat")) {
		lua_pushnil(L);
		lua_pushliteral(L, "plant job unavailable");
		return 2;
	}
	lua_getfield(L, job, "area_id");
	const int job_area = absoluteIndex(L, -1);
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	lua_getfield(L, job, "target");
	const int target = absoluteIndex(L, -1);
	callApiResults(L, api, "inspect_default_wheat_plant_site",
			{village_id, job_area, work_pos, target}, 2);
	const int site_err = absoluteIndex(L, -1);
	const int site = absoluteIndex(L, -2);
	if (!lua_toboolean(L, site)) {
		lua_pushnil(L);
		lua_pushvalue(L, site_err);
		return 2;
	}
	lua_getfield(L, job, "expected");
	const int expected = absoluteIndex(L, -1);
	lua_getfield(L, expected, "param2");
	const int expected_param2 = absoluteIndex(L, -1);
	lua_getfield(L, site, "soil_param2");
	const int soil_param2 = absoluteIndex(L, -1);
	const bool param_matches = luaValuesEqual(L, expected_param2, soil_param2);
	lua_pop(L, 3);
	if (!fieldEqualsField(L, site, "actor", job, "actor") || !param_matches) {
		lua_pushnil(L);
		lua_pushliteral(L, "field site changed");
		return 2;
	}
	callApiResults(L, api, "get_active_resident", {village_id, resident_id}, 1);
	const int object = absoluteIndex(L, -1);
	if (!lua_toboolean(L, object) || !callMethod(L, object, "get_pos", {}, 1))
		lua_pushnil(L);
	const int position = absoluteIndex(L, -1);
	if (!lua_toboolean(L, position)) {
		lua_pushnil(L);
		lua_pushliteral(L, "resident is not active");
		return 2;
	}
	if (truthyField(L, job, "gallery_plan_id")) {
		pushFields(
				L, {"resource_areas", "quarry_gallery", "projects", "sectors",
						   "sector_approach_bounds", "boundary", "meeting", "stockpile"});
		const int fields = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_fields", {village_id, fields}, 1);
		const int village = absoluteIndex(L, -1);
		if (!lua_toboolean(L, village)) {
			lua_pushnil(L);
			lua_pushliteral(L, "village record unavailable");
			return 2;
		}
		if (!hasApiFunction(L, api, "gallery_plan_access_valid")) {
			lua_pushnil(L);
			lua_pushliteral(L, "gallery return route is no longer reachable");
			return 2;
		}
		lua_getfield(L, village, "quarry_gallery");
		const int quarry_gallery = absoluteIndex(L, -1);
		callApiResults(L, api, "gallery_plan_access_valid",
				{village, quarry_gallery, target, position}, 1);
		const bool reachable = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!reachable) {
			lua_pushnil(L);
			lua_pushliteral(L, "gallery return route is no longer reachable");
			return 2;
		}
	}
	double px = 0, py = 0, pz = 0;
	double wx = 0, wy = 0, wz = 0;
	if (!readPosition(L, position, &px, &py, &pz) ||
			!readPosition(L, work_pos, &wx, &wy, &wz)) {
		lua_pushnil(L);
		lua_pushliteral(L, "resident out of reach");
		return 2;
	}
	const double dx = px - wx;
	const double dy = py - wy;
	const double dz = pz - wz;
	if (dx * dx + dy * dy + dz * dz > 6.25) {
		lua_pushnil(L);
		lua_pushliteral(L, "resident out of reach");
		return 2;
	}
	pushPosition(L, wx, wy + 1, wz);
	const int crop = absoluteIndex(L, -1);
	callCoreResults(L, "line_of_sight", {position, crop}, 1);
	const bool sight = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!sight) {
		lua_pushnil(L);
		lua_pushliteral(L, "field site obstructed");
		return 2;
	}
	lua_pushvalue(L, job);
	return 1;
}

int checkWheatPlantJob(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	return checkWheatPlantJobImpl(L, api, 1, 2, 3, 4);
}

int prepareWheatPlant(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int village_id = 1;
	const int resident_id = 2;
	const int job_id = 3;
	const int token = 4;
	callApiResults(
			L, api, "check_wheat_plant_job", {village_id, resident_id, job_id, token}, 2);
	const int err = absoluteIndex(L, -1);
	const int checked = absoluteIndex(L, -2);
	if (!lua_toboolean(L, checked)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, err);
		return 2;
	}
	pushResidentCarry(L, village_id, resident_id);
	const int carry = absoluteIndex(L, -1);
	if (!lua_toboolean(L, carry) || truthyField(L, carry, "transfer"))
		return pushBoolFailure(L, false, "resident transfer pending");
	lua_getfield(L, carry, "stack");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	if (!pushItemStack(L, -1))
		return pushBoolFailure(L, false, "resident needs one wheat seed");
	const int seed = absoluteIndex(L, -1);
	const std::string seed_name = itemStackGetName(L, seed);
	const double seed_count = itemStackGetCount(L, seed);
	if (seed_name != "farming:seed_wheat" || seed_count != 1.0)
		return pushBoolFailure(L, false, "resident needs one wheat seed");
	const std::string seed_before = itemStackToString(L, seed);
	pushJobFields(L, village_id, job_id, {"kind", "plant_phase"});
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !stringFieldEquals(L, job, "kind", "plant_wheat"))
		return pushBoolFailure(L, false, "plant job unavailable");
	if (truthyField(L, job, "plant_phase"))
		return pushBoolFailure(L, false, "planting already prepared");
	lua_createtable(L, 0, 3);
	const int updates = absoluteIndex(L, -1);
	setStringField(L, updates, "plant_phase", "prepared");
	lua_pushvalue(L, resident_id);
	lua_setfield(L, updates, "resident");
	lua_pushlstring(L, seed_before.data(), seed_before.size());
	lua_setfield(L, updates, "seed_before");
	callCoreResults(
			L, "native_village_store_set_job_fields", {village_id, job_id, updates}, 1);
	const bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored)
		return pushBoolFailure(L, false, "could not save planting intent");
	return pushBoolFailure(L, true, "");
}

int commitWheatPlant(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int village_id = 1;
	const int resident_id = 2;
	const int job_id = 3;
	const int token = 4;
	callApiResults(
			L, api, "check_wheat_plant_job", {village_id, resident_id, job_id, token}, 2);
	const int checked_err = absoluteIndex(L, -1);
	const int checked = absoluteIndex(L, -2);
	if (!lua_toboolean(L, checked)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, checked_err);
		return 2;
	}
	pushJobFields(L, village_id, job_id,
			{"kind", "plant_phase", "resident", "seed_before", "work_pos"});
	const int job = absoluteIndex(L, -1);
	pushResidentCarry(L, village_id, resident_id);
	const int carry = absoluteIndex(L, -1);
	bool state_ok = lua_toboolean(L, job) && lua_toboolean(L, carry) &&
					stringFieldEquals(L, job, "kind", "plant_wheat") &&
					stringFieldEquals(L, job, "plant_phase", "prepared") &&
					fieldEquals(L, job, "resident", resident_id) &&
					!truthyField(L, carry, "transfer") &&
					fieldEqualsField(L, carry, "stack", job, "seed_before");
	if (!state_ok)
		return pushBoolFailure(L, false, "planting intent changed");
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	double wx = 0, wy = 0, wz = 0;
	readPosition(L, work_pos, &wx, &wy, &wz);
	pushPosition(L, wx, wy + 1, wz);
	const int crop = absoluteIndex(L, -1);
	callApiResults(L, api, "get_active_resident", {village_id, resident_id}, 1);
	const int object = absoluteIndex(L, -1);
	if (!lua_toboolean(L, object) || !hasApiFunction(L, api, "place_default_wheat_seed"))
		return pushBoolFailure(L, false, "farming unavailable or resident is not active");
	lua_getfield(L, job, "seed_before");
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
	}
	if (!pushItemStack(L, -1))
		return pushBoolFailure(L, false, "placement requires inspection");
	const int seed_arg = absoluteIndex(L, -1);
	lua_createtable(L, 0, 3);
	const int pointed = absoluteIndex(L, -1);
	setStringField(L, pointed, "type", "node");
	lua_pushvalue(L, work_pos);
	lua_setfield(L, pointed, "under");
	lua_pushvalue(L, crop);
	lua_setfield(L, pointed, "above");
	callApiResults(L, api, "place_default_wheat_seed", {seed_arg, object, pointed}, 1);
	const int remaining = absoluteIndex(L, -1);
	const bool have_remaining = lua_toboolean(L, remaining) != 0;
	callCoreResults(L, "get_node_or_nil", {crop}, 1);
	const int node = absoluteIndex(L, -1);
	const bool have_node = lua_toboolean(L, node) != 0;
	bool placement_ok = have_remaining && have_node;
	if (placement_ok) {
		const std::string node_name = stringField(L, node, "name");
		placement_ok = isWheatNodeName(node_name);
	}
	if (placement_ok) {
		const bool remaining_empty = itemStackIsEmpty(L, remaining);
		if (!remaining_empty) {
			const std::string remaining_text = itemStackToString(L, remaining);
			lua_pushlstring(L, remaining_text.data(), remaining_text.size());
			const int text_index = absoluteIndex(L, -1);
			placement_ok = fieldEquals(L, job, "seed_before", text_index);
		}
	}
	if (!placement_ok)
		return pushBoolFailure(L, false, "placement requires inspection");
	pushJobFields(
			L, village_id, job_id, {"kind", "plant_phase", "resident", "seed_before"});
	const int rejob = absoluteIndex(L, -1);
	pushResidentCarry(L, village_id, resident_id);
	const int recarry = absoluteIndex(L, -1);
	callApiResults(L, api, "has_job_lease", {village_id, resident_id, job_id, token}, 1);
	const bool leased = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const bool final_state_ok =
			leased && lua_toboolean(L, rejob) && lua_toboolean(L, recarry) &&
			stringFieldEquals(L, rejob, "kind", "plant_wheat") &&
			stringFieldEquals(L, rejob, "plant_phase", "prepared") &&
			fieldEquals(L, rejob, "resident", resident_id) &&
			!truthyField(L, recarry, "transfer") &&
			fieldEqualsField(L, recarry, "stack", rejob, "seed_before");
	if (!final_state_ok)
		return pushBoolFailure(L, false, "placement requires inspection");
	lua_createtable(L, 0, 1);
	const int clear_carry = absoluteIndex(L, -1);
	setStringField(L, clear_carry, "carried", "");
	callCoreResults(L, "native_village_store_set_resident_fields",
			{village_id, resident_id, clear_carry}, 1);
	bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored)
		return pushBoolFailure(
				L, false, "plant placed but village state could not be saved");
	lua_createtable(L, 0, 1);
	const int committed = absoluteIndex(L, -1);
	setStringField(L, committed, "plant_phase", "committed");
	callCoreResults(
			L, "native_village_store_set_job_fields", {village_id, job_id, committed}, 1);
	stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored) {
		lua_createtable(L, 0, 1);
		const int restore = absoluteIndex(L, -1);
		lua_getfield(L, rejob, "seed_before");
		lua_setfield(L, restore, "carried");
		callCoreResults(L, "native_village_store_set_resident_fields",
				{village_id, resident_id, restore}, 0);
		return pushBoolFailure(
				L, false, "plant placed but village state could not be saved");
	}
	return pushBoolFailure(L, true, "");
}

int plantHandler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int job = 1;
	const int village_id = 3;
	const int resident_id = 4;
	const int lease = 5;
	if (!stringFieldEquals(L, job, "plant_phase", "prepared")) {
		lua_getfield(L, lease, "job_id");
		const int lease_job = absoluteIndex(L, -1);
		lua_getfield(L, lease, "token");
		const int lease_token = absoluteIndex(L, -1);
		callApiResults(L, api, "prepare_wheat_plant",
				{village_id, resident_id, lease_job, lease_token}, 1);
		const bool prepared = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!prepared) {
			lua_pushliteral(L, "retry");
			return 1;
		}
	}
	lua_getfield(L, lease, "job_id");
	const int commit_job = absoluteIndex(L, -1);
	lua_getfield(L, lease, "token");
	const int commit_token = absoluteIndex(L, -1);
	callApiResults(L, api, "commit_wheat_plant",
			{village_id, resident_id, commit_job, commit_token}, 0);
	lua_pushliteral(L, "retry");
	return 1;
}

int retryWheatPlant(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int helpers = lua_upvalueindex(2);
	const int village_id = 1;
	const int job_id = 2;
	const int actor = 3;
	if (luaExpireLeased(L, helpers, village_id, job_id))
		return pushBoolFailure(L, false, "job is leased");
	pushJobFields(L, village_id, job_id,
			{"kind", "plant_phase", "actor", "area_id", "work_pos", "target", "expected",
					"seed_before", "resident"});
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !stringFieldEquals(L, job, "kind", "plant_wheat") ||
			!stringFieldEquals(L, job, "plant_phase", "prepared"))
		return pushBoolFailure(L, false, "no prepared planting");
	if (!fieldEquals(L, job, "actor", actor))
		return pushBoolFailure(L, false, "invalid actor");
	lua_getfield(L, job, "resident");
	const int job_resident = absoluteIndex(L, -1);
	pushResidentCarry(L, village_id, job_resident);
	const int carry = absoluteIndex(L, -1);
	if (!lua_toboolean(L, carry) || truthyField(L, carry, "transfer") ||
			!fieldEqualsField(L, carry, "stack", job, "seed_before"))
		return pushBoolFailure(L, false, "carried seed changed");
	lua_getfield(L, job, "area_id");
	const int job_area = absoluteIndex(L, -1);
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	lua_getfield(L, job, "target");
	const int target = absoluteIndex(L, -1);
	callApiResults(L, api, "inspect_default_wheat_plant_site",
			{village_id, job_area, work_pos, target}, 2);
	const int site_err = absoluteIndex(L, -1);
	const int site = absoluteIndex(L, -2);
	if (!lua_toboolean(L, site)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, site_err);
		return 2;
	}
	lua_getfield(L, job, "expected");
	const int expected = absoluteIndex(L, -1);
	const bool soil_matches =
			fieldEqualsField(L, site, "soil_param2", expected, "param2");
	if (!fieldEquals(L, site, "actor", actor) || !soil_matches)
		return pushBoolFailure(L, false, "field site changed");
	pushFields(L, {"plant_phase", "seed_before", "resident"});
	const int clear_fields = absoluteIndex(L, -1);
	callCoreResults(L, "native_village_store_clear_job_fields",
			{village_id, job_id, clear_fields}, 1);
	const bool cleared = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!cleared)
		return pushBoolFailure(L, false, "could not save planting retry");
	return pushBoolFailure(L, true, "");
}

bool fieldUnavailableOrProtected(lua_State *L, int api, int work_pos, int crop, int actor)
{
	callApiResults(L, api, "is_safe_node_position", {work_pos}, 1);
	bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (safe) {
		callApiResults(L, api, "is_safe_node_position", {crop}, 1);
		safe = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	if (!safe)
		return true;
	callCoreResults(L, "is_protected", {work_pos, actor}, 1);
	bool protected_pos = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (protected_pos)
		return true;
	callCoreResults(L, "is_protected", {crop, actor}, 1);
	protected_pos = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return protected_pos;
}

int acknowledgeWheatPlant(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int helpers = lua_upvalueindex(2);
	const int village_id = 1;
	const int job_id = 2;
	const int actor = 3;
	if (luaExpireLeased(L, helpers, village_id, job_id))
		return pushBoolFailure(L, false, "job is leased");
	pushJobFields(L, village_id, job_id,
			{"kind", "plant_phase", "actor", "work_pos", "resident"});
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !stringFieldEquals(L, job, "kind", "plant_wheat") ||
			!stringFieldEquals(L, job, "plant_phase", "committed"))
		return pushBoolFailure(L, false, "no committed planting");
	if (!fieldEquals(L, job, "actor", actor))
		return pushBoolFailure(L, false, "invalid actor");
	lua_getfield(L, job, "resident");
	const int job_resident = absoluteIndex(L, -1);
	pushResidentCarry(L, village_id, job_resident);
	const int carry = absoluteIndex(L, -1);
	if (!lua_toboolean(L, carry) || truthyField(L, carry, "transfer")) {
		lua_pushboolean(L, 0);
		lua_pushliteral(L, "resident carry changed");
		return 2;
	}
	lua_getfield(L, carry, "stack");
	const bool carry_empty = emptyOrNilString(L, -1);
	lua_pop(L, 1);
	if (!carry_empty)
		return pushBoolFailure(L, false, "resident carry changed");
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	double wx = 0, wy = 0, wz = 0;
	readPosition(L, work_pos, &wx, &wy, &wz);
	pushPosition(L, wx, wy + 1, wz);
	const int crop = absoluteIndex(L, -1);
	if (fieldUnavailableOrProtected(L, api, work_pos, crop, actor))
		return pushBoolFailure(L, false, "field unavailable or protected");
	callCoreResults(L, "get_node_or_nil", {crop}, 1);
	const int node = absoluteIndex(L, -1);
	const bool have_node = lua_toboolean(L, node) != 0;
	if (!have_node || !isWheatNodeName(stringField(L, node, "name")))
		return pushBoolFailure(L, false, "expected wheat unavailable");
	callCoreResults(L, "native_village_store_remove_job", {village_id, job_id}, 1);
	const bool removed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!removed)
		return pushBoolFailure(L, false, "could not save planting acknowledgement");
	return pushBoolFailure(L, true, "");
}

int acceptWheatPlant(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int helpers = lua_upvalueindex(2);
	const int village_id = 1;
	const int job_id = 2;
	const int actor = 3;
	if (luaExpireLeased(L, helpers, village_id, job_id))
		return pushBoolFailure(L, false, "job is leased");
	pushJobFields(L, village_id, job_id,
			{"kind", "plant_phase", "actor", "work_pos", "seed_before", "resident"});
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !stringFieldEquals(L, job, "kind", "plant_wheat") ||
			!stringFieldEquals(L, job, "plant_phase", "prepared"))
		return pushBoolFailure(L, false, "no prepared planting");
	if (!fieldEquals(L, job, "actor", actor))
		return pushBoolFailure(L, false, "invalid actor");
	lua_getfield(L, job, "resident");
	const int job_resident = absoluteIndex(L, -1);
	pushResidentCarry(L, village_id, job_resident);
	const int carry = absoluteIndex(L, -1);
	if (!lua_toboolean(L, carry) || truthyField(L, carry, "transfer") ||
			!fieldEqualsField(L, carry, "stack", job, "seed_before"))
		return pushBoolFailure(L, false, "carried seed changed");
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	double wx = 0, wy = 0, wz = 0;
	readPosition(L, work_pos, &wx, &wy, &wz);
	pushPosition(L, wx, wy + 1, wz);
	const int crop = absoluteIndex(L, -1);
	if (fieldUnavailableOrProtected(L, api, work_pos, crop, actor))
		return pushBoolFailure(L, false, "field unavailable or protected");
	callCoreResults(L, "get_node_or_nil", {crop}, 1);
	const int node = absoluteIndex(L, -1);
	const bool have_node = lua_toboolean(L, node) != 0;
	if (!have_node || !isWheatNodeName(stringField(L, node, "name")))
		return pushBoolFailure(L, false, "expected wheat unavailable");
	lua_createtable(L, 0, 1);
	const int clear_carry = absoluteIndex(L, -1);
	setStringField(L, clear_carry, "carried", "");
	callCoreResults(L, "native_village_store_set_resident_fields",
			{village_id, job_resident, clear_carry}, 1);
	bool stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored)
		return pushBoolFailure(L, false, "could not save accepted planting");
	lua_createtable(L, 0, 1);
	const int committed = absoluteIndex(L, -1);
	setStringField(L, committed, "plant_phase", "committed");
	callCoreResults(
			L, "native_village_store_set_job_fields", {village_id, job_id, committed}, 1);
	stored = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!stored) {
		lua_createtable(L, 0, 1);
		const int restore = absoluteIndex(L, -1);
		lua_getfield(L, job, "seed_before");
		lua_setfield(L, restore, "carried");
		callCoreResults(L, "native_village_store_set_resident_fields",
				{village_id, job_resident, restore}, 0);
		return pushBoolFailure(L, false, "could not save accepted planting");
	}
	return pushBoolFailure(L, true, "");
}

} // namespace

int ModApiFmMob::l_native_village_register_wheat_planting_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int api = 1;
	const int helpers = 2;
	struct Method
	{
		const char *name;
		lua_CFunction function;
	};
	static constexpr Method methods[] = {
			{"queue_wheat_plant", queueWheatPlant},
			{"check_wheat_plant_job", checkWheatPlantJob},
			{"prepare_wheat_plant", prepareWheatPlant},
			{"commit_wheat_plant", commitWheatPlant},
			{"retry_wheat_plant", retryWheatPlant},
			{"acknowledge_wheat_plant", acknowledgeWheatPlant},
			{"accept_wheat_plant", acceptWheatPlant},
	};
	for (const Method &method : methods) {
		lua_pushvalue(L, api);
		lua_pushvalue(L, helpers);
		lua_pushcclosure(L, method.function, 2);
		lua_setfield(L, api, method.name);
	}
	lua_getfield(L, api, "register_job_handler");
	if (lua_isfunction(L, -1)) {
		lua_pushliteral(L, "plant_wheat");
		lua_pushvalue(L, api);
		lua_pushvalue(L, helpers);
		lua_pushcclosure(L, plantHandler, 2);
		lua_call(L, 2, 0);
	} else {
		lua_pop(L, 1);
	}
	return 0;
}
