// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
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

int pushNilMessage(lua_State *L, const std::string &message)
{
	lua_pushnil(L);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int pushFalseMessage(lua_State *L, const std::string &message)
{
	lua_pushboolean(L, 0);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int pushFalseValueMessage(lua_State *L, int value, const std::string &fallback)
{
	lua_pushboolean(L, 0);
	value = absoluteIndex(L, value);
	if (lua_toboolean(L, value))
		lua_pushvalue(L, value);
	else
		lua_pushlstring(L, fallback.data(), fallback.size());
	return 2;
}

int pushNilValueMessage(lua_State *L, int value)
{
	lua_pushnil(L);
	lua_pushvalue(L, absoluteIndex(L, value));
	return 2;
}

int pushNilFallbackMessage(lua_State *L, int value, const std::string &fallback)
{
	lua_pushnil(L);
	value = absoluteIndex(L, value);
	if (lua_toboolean(L, value))
		lua_pushvalue(L, value);
	else
		lua_pushlstring(L, fallback.data(), fallback.size());
	return 2;
}

void ensureArguments(lua_State *L, int count)
{
	if (lua_gettop(L) < count)
		lua_settop(L, count);
}

bool rawString(lua_State *L, int index, std::string *out)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	if (out)
		out->assign(text ? text : "", length);
	return true;
}

bool fieldString(lua_State *L, int table, const char *name, std::string *out)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool ok = rawString(L, -1, out);
	lua_pop(L, 1);
	return ok;
}

bool resourceName(const std::string &text)
{
	const std::size_t colon = text.find(':');
	if (colon == std::string::npos || colon == 0 || colon + 1 >= text.size())
		return false;
	if (text.find(':', colon + 1) != std::string::npos)
		return false;
	for (std::size_t index = 0; index < text.size(); ++index) {
		if (index == colon)
			continue;
		const unsigned char character = static_cast<unsigned char>(text[index]);
		if (!std::isalnum(character) && character != '_' && character != '-')
			return false;
	}
	return true;
}

bool integerInRange(const double value, const double minimum, const double maximum)
{
	return std::isfinite(value) && std::floor(value) == value && value >= minimum &&
		   value <= maximum;
}

bool validIdValue(lua_State *L, int deps, int value)
{
	value = absoluteIndex(L, value);
	callApiResults(L, deps, "valid_id", {value}, 1);
	const bool valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return valid;
}

bool fieldValidId(lua_State *L, int deps, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const int value = absoluteIndex(L, -1);
	const bool valid = validIdValue(L, deps, value);
	lua_pop(L, 1);
	return valid;
}

bool positionValue(lua_State *L, int deps, int value, int *result)
{
	value = absoluteIndex(L, value);
	callApiResults(L, deps, "position", {value}, 1);
	*result = absoluteIndex(L, -1);
	return lua_toboolean(L, -1) != 0;
}

bool samePositionValue(lua_State *L, int deps, int first, int second)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	callApiResults(L, deps, "same_position", {first, second}, 1);
	const bool same = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return same;
}

double numberOrZero(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	double value = 0;
	if (lua_toboolean(L, -1) && lua_isnumber(L, -1))
		value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return value;
}

double nonnegativeNumberField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	double value = 0;
	if (lua_type(L, -1) == LUA_TNUMBER) {
		const double raw = lua_tonumber(L, -1);
		if (std::isfinite(raw))
			value = std::max(0.0, raw);
	}
	lua_pop(L, 1);
	return value;
}

bool readNumberField(lua_State *L, int table, const char *name, double *value)
{
	lua_getfield(L, table, name);
	const bool ok = lua_type(L, -1) == LUA_TNUMBER;
	if (ok)
		*value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return ok;
}

bool truthyValue(lua_State *L, int index)
{
	return lua_toboolean(L, absoluteIndex(L, index)) != 0;
}

bool isNilValue(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	return lua_isnoneornil(L, index) != 0;
}

bool fieldTruthy(lua_State *L, int table, const char *name)
{
	table = absoluteIndex(L, table);
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isCropNode(const std::string &node, std::string *seed_name)
{
	const std::size_t colon = node.find(':');
	if (colon == std::string::npos || colon == 0)
		return false;
	for (std::size_t index = 0; index < colon; ++index) {
		const unsigned char character = static_cast<unsigned char>(node[index]);
		if (!std::isalnum(character) && character != '_' && character != '-')
			return false;
	}
	const std::string rest = node.substr(colon + 1);
	const std::size_t split = rest.rfind('_');
	if (split == std::string::npos || split == 0 || split + 1 >= rest.size())
		return false;
	const std::string name = rest.substr(0, split);
	const std::string stage = rest.substr(split + 1);
	for (unsigned char character : name) {
		if (!std::isalnum(character) && character != '_' && character != '-')
			return false;
	}
	for (unsigned char character : stage) {
		if (!std::isdigit(character))
			return false;
	}
	if (seed_name)
		*seed_name = node.substr(0, colon) + ":seed_" + name;
	return true;
}

bool allowedAdapter(const std::string &adapter)
{
	return containsString(
			{"lumber", "wheat", "crop", "field_flora", "grade", "room_extension", "snow",
					"quarry_overburden", "quarry_descent", "quarry_descent_clearance",
					"quarry_escape", "stuck_path_cut", "path_repair_cut"},
			adapter);
}

bool adapterNeedsSeed(const std::string &adapter)
{
	return !containsString(
			{"grade", "field_flora", "room_extension", "snow", "quarry_overburden",
					"quarry_descent", "quarry_descent_clearance", "quarry_escape",
					"stuck_path_cut", "path_repair_cut"},
			adapter);
}

const char *fillReservation(lua_State *L, int managed, int reservation,
		const char *error_message, int managed_fields)
{
	const int start = lua_gettop(L);
	if (!lua_istable(L, reservation)) {
		lua_settop(L, start);
		return error_message;
	}
	lua_getfield(L, reservation, "index");
	const bool index_ok =
			lua_type(L, -1) == LUA_TNUMBER && integerInRange(lua_tonumber(L, -1), 1, 32);
	lua_pop(L, 1);
	lua_getfield(L, managed, "seed");
	const int seed = absoluteIndex(L, -1);
	const bool name_ok = fieldEqualsValue(L, reservation, "name", seed);
	lua_pop(L, 1);
	lua_getfield(L, reservation, "count");
	const bool count_ok = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
	lua_pop(L, 1);
	if (!index_ok || !name_ok || !count_ok) {
		lua_settop(L, start);
		return error_message;
	}
	lua_createtable(L, 0, 3);
	const int copy = absoluteIndex(L, -1);
	copyField(L, reservation, "index", copy);
	copyField(L, reservation, "name", copy);
	copyField(L, reservation, "count", copy);
	lua_setfield(L, managed_fields, "sapling_reservation");
	lua_settop(L, start);
	return nullptr;
}

std::string fillLumber(lua_State *L, int deps, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, start);
		return std::string(message);
	};
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	if (!lua_istable(L, fields))
		return fail("invalid lumber gather metadata");
	std::string tree_key;
	if (!fieldString(L, fields, "tree_key", &tree_key) || tree_key.empty() ||
			tree_key.size() > 256)
		return fail("invalid lumber gather metadata");
	lua_getfield(L, fields, "tree_base");
	const int tree_base_value = absoluteIndex(L, -1);
	int tree_base = 0;
	if (!positionValue(L, deps, tree_base_value, &tree_base))
		return fail("invalid lumber gather metadata");
	lua_getfield(L, fields, "tree_cells");
	const int tree_cells = absoluteIndex(L, -1);
	const std::size_t cell_count =
			lua_istable(L, tree_cells) ? lua_objlen(L, tree_cells) : 0;
	if (!lua_istable(L, tree_cells) || cell_count < 1 || cell_count > 4)
		return fail("invalid lumber gather metadata");
	lua_getfield(L, fields, "sapling_reservation");
	const int reservation = absoluteIndex(L, -1);
	if (!lua_istable(L, reservation))
		return fail("invalid lumber gather metadata");
	lua_createtable(L, 0, 0);
	const int cells = absoluteIndex(L, -1);
	for (std::size_t index = 1; index <= cell_count; ++index) {
		lua_rawgeti(L, tree_cells, static_cast<lua_Integer>(index));
		const int cell_value = absoluteIndex(L, -1);
		int cell_position = 0;
		const bool ok = positionValue(L, deps, cell_value, &cell_position);
		if (!ok)
			return fail("invalid lumber tree cell");
		rawArrayAppend(L, cells, cell_position);
		lua_pop(L, 2);
	}
	const char *reservation_error = fillReservation(
			L, managed, reservation, "invalid sapling reservation", managed_fields);
	if (reservation_error)
		return fail(reservation_error);
	lua_pushlstring(L, tree_key.data(), tree_key.size());
	lua_setfield(L, managed_fields, "tree_key");
	lua_pushvalue(L, tree_base);
	lua_setfield(L, managed_fields, "tree_base");
	lua_pushvalue(L, cells);
	lua_setfield(L, managed_fields, "tree_cells");
	lua_settop(L, start);
	return "";
}

std::string fillWheat(lua_State *L, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	int reservation = 0;
	if (lua_istable(L, fields)) {
		lua_getfield(L, fields, "sapling_reservation");
		reservation = absoluteIndex(L, -1);
	} else {
		lua_pushnil(L);
		reservation = absoluteIndex(L, -1);
	}
	const char *reservation_error = fillReservation(
			L, managed, reservation, "invalid wheat seed reservation", managed_fields);
	lua_settop(L, start);
	if (reservation_error)
		return reservation_error;
	return "";
}

std::string fillCrop(lua_State *L, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	std::string crop_node, soil_node, seed;
	bool crop_string = false, soil_string = false;
	if (lua_istable(L, fields)) {
		lua_getfield(L, fields, "crop_node");
		crop_string = rawString(L, -1, &crop_node);
		lua_pop(L, 1);
		lua_getfield(L, fields, "soil_node");
		soil_string = rawString(L, -1, &soil_node);
		lua_pop(L, 1);
	}
	lua_getfield(L, managed, "seed");
	const bool seed_string = rawString(L, -1, &seed);
	lua_pop(L, 1);
	std::string seed_name;
	const bool parsed = crop_string && isCropNode(crop_node, &seed_name);
	if (!lua_istable(L, fields) || !crop_string || crop_node.size() > 128 ||
			!resourceName(crop_node) || !soil_string || soil_node.size() > 128 ||
			!resourceName(soil_node) || !parsed || !seed_string || seed != seed_name) {
		lua_settop(L, start);
		return "invalid managed crop metadata";
	}
	lua_getfield(L, fields, "crop_node");
	lua_setfield(L, managed_fields, "crop_node");
	lua_getfield(L, fields, "soil_node");
	lua_setfield(L, managed_fields, "soil_node");
	lua_getfield(L, fields, "sapling_reservation");
	const int reservation = absoluteIndex(L, -1);
	const char *reservation_error = fillReservation(
			L, managed, reservation, "invalid crop seed reservation", managed_fields);
	lua_settop(L, start);
	if (reservation_error)
		return reservation_error;
	return "";
}

std::string fillFieldFlora(lua_State *L, int deps, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	if (!lua_istable(L, fields)) {
		lua_settop(L, start);
		return "invalid field clearance metadata";
	}
	lua_getfield(L, fields, "soil");
	const int soil_value = absoluteIndex(L, -1);
	int soil_position = 0;
	if (!positionValue(L, deps, soil_value, &soil_position)) {
		lua_settop(L, start);
		return "invalid field clearance metadata";
	}
	lua_setfield(L, managed_fields, "field_soil");
	lua_settop(L, start);
	return "";
}

std::string fillSnow(lua_State *L, int deps, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, start);
		return std::string(message);
	};
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	if (!lua_istable(L, fields))
		return fail("invalid snow road metadata");
	lua_getfield(L, fields, "road_pos");
	const int road_pos_value = absoluteIndex(L, -1);
	int road_pos = 0;
	if (!positionValue(L, deps, road_pos_value, &road_pos))
		return fail("invalid snow road metadata");
	lua_setfield(L, managed_fields, "snow_road_pos");
	lua_getfield(L, fields, "road_expected");
	const bool expected_ok =
			lua_type(L, -1) == LUA_TNUMBER && integerInRange(lua_tonumber(L, -1), 0, 255);
	const double expected = expected_ok ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	if (!expected_ok)
		return fail("invalid snow road metadata");
	setNumberField(L, managed_fields, "snow_road_expected", expected);
	lua_settop(L, start);
	return "";
}

std::string fillHoleField(lua_State *L, int deps, int managed, int managed_fields,
		const char *error_message)
{
	const int start = lua_gettop(L);
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	if (!lua_istable(L, fields)) {
		lua_settop(L, start);
		return error_message;
	}
	lua_getfield(L, fields, "hole");
	const int hole_value = absoluteIndex(L, -1);
	int hole_position = 0;
	if (!positionValue(L, deps, hole_value, &hole_position)) {
		lua_settop(L, start);
		return error_message;
	}
	lua_setfield(L, managed_fields, "quarry_escape_hole");
	lua_settop(L, start);
	return "";
}

std::string fillPathRepair(lua_State *L, int deps, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	if (!lua_istable(L, fields)) {
		lua_settop(L, start);
		return "invalid path repair metadata";
	}
	lua_getfield(L, fields, "hole");
	const int hole_value = absoluteIndex(L, -1);
	int hole_position = 0;
	if (!positionValue(L, deps, hole_value, &hole_position)) {
		lua_settop(L, start);
		return "invalid path repair metadata";
	}
	lua_getfield(L, fields, "stockpile");
	const int stockpile_value = absoluteIndex(L, -1);
	int stockpile_position = 0;
	if (!positionValue(L, deps, stockpile_value, &stockpile_position)) {
		lua_settop(L, start);
		return "invalid path repair metadata";
	}
	lua_setfield(L, managed_fields, "path_repair_stock_target");
	lua_pushvalue(L, hole_position);
	lua_setfield(L, managed_fields, "path_repair_hole");
	lua_settop(L, start);
	return "";
}

std::string fillStuckPath(lua_State *L, int deps, int managed, int managed_fields)
{
	const int start = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, start);
		return std::string(message);
	};
	lua_getfield(L, managed, "fields");
	const int fields = absoluteIndex(L, -1);
	if (!lua_istable(L, fields))
		return fail("invalid stuck-path metadata");
	lua_getfield(L, fields, "stuck_from");
	const int from_value = absoluteIndex(L, -1);
	int from_position = 0;
	if (!positionValue(L, deps, from_value, &from_position))
		return fail("invalid stuck-path metadata");
	lua_getfield(L, fields, "stuck_target");
	const int target_value = absoluteIndex(L, -1);
	int target_position = 0;
	if (!positionValue(L, deps, target_value, &target_position))
		return fail("invalid stuck-path metadata");
	lua_getfield(L, fields, "stuck_detour");
	if (!lua_isnil(L, -1) && lua_type(L, -1) != LUA_TBOOLEAN)
		return fail("invalid stuck-path detour metadata");
	lua_pop(L, 1);
	lua_getfield(L, fields, "stuck_depth");
	if (!lua_isnil(L, -1)) {
		const bool depth_ok = lua_type(L, -1) == LUA_TNUMBER &&
							  integerInRange(lua_tonumber(L, -1), 1, 4);
		lua_pop(L, 1);
		if (!depth_ok)
			return fail("invalid stuck-path depth metadata");
	} else {
		lua_pop(L, 1);
	}
	lua_setfield(L, managed_fields, "stuck_target");
	lua_pushvalue(L, from_position);
	lua_setfield(L, managed_fields, "stuck_from");
	copyField(L, fields, "stuck_detour", managed_fields);
	copyField(L, fields, "stuck_depth", managed_fields);
	lua_settop(L, start);
	return "";
}

std::string populateManagedFields(lua_State *L, int deps, int managed,
		const std::string &adapter, int managed_fields)
{
	setStringField(L, managed_fields, "managed_adapter", adapter);
	copyField(L, managed, "role", managed_fields);
	copyField(L, managed, "priority", managed_fields);
	if (adapter == "grade" || adapter == "room_extension") {
		if (!fieldValidId(L, deps, managed, "plan_id"))
			return "invalid managed work plan metadata";
		lua_getfield(L, managed, "plan_id");
		lua_setfield(L, managed_fields,
				adapter == "grade" ? "grade_plan_id" : "room_extension_id");
	} else {
		lua_getfield(L, managed, "seed");
		lua_setfield(L, managed_fields, "sapling_name");
	}
	if (adapter == "lumber")
		return fillLumber(L, deps, managed, managed_fields);
	if (adapter == "wheat")
		return fillWheat(L, managed, managed_fields);
	if (adapter == "crop")
		return fillCrop(L, managed, managed_fields);
	if (adapter == "field_flora")
		return fillFieldFlora(L, deps, managed, managed_fields);
	if (adapter == "snow")
		return fillSnow(L, deps, managed, managed_fields);
	if (adapter == "path_repair_cut")
		return fillPathRepair(L, deps, managed, managed_fields);
	if (adapter == "quarry_escape")
		return fillHoleField(
				L, deps, managed, managed_fields, "invalid quarry escape metadata");
	if (adapter == "stuck_path_cut")
		return fillStuckPath(L, deps, managed, managed_fields);
	lua_getfield(L, managed, "fields");
	const bool has_fields = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_fields)
		return "unexpected wheat gather metadata";
	return "";
}

bool snowRoadValid(
		lua_State *L, int deps, int api, int work, int managed_fields, int site)
{
	const int start = lua_gettop(L);
	auto cleanup = [&]() { lua_settop(L, start); };
	lua_getfield(L, managed_fields, "snow_road_pos");
	const int road_pos = absoluteIndex(L, -1);
	if (!lua_toboolean(L, road_pos) || !lua_istable(L, road_pos)) {
		cleanup();
		return false;
	}
	callApiResults(L, api, "is_safe_node_position", {road_pos}, 1);
	const bool safe_node = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!safe_node) {
		cleanup();
		return false;
	}
	callCoreResults(L, "get_node_or_nil", {road_pos}, 1);
	const int road = absoluteIndex(L, -1);
	if (!lua_toboolean(L, road) || !lua_istable(L, road)) {
		cleanup();
		return false;
	}
	callApiResults(L, api, "is_safe_road_surface", {road}, 1);
	const bool safe_surface = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!safe_surface) {
		cleanup();
		return false;
	}
	if (!fieldEqualsField(L, work, "x", road_pos, "x") ||
			!fieldEqualsField(L, work, "z", road_pos, "z")) {
		cleanup();
		return false;
	}
	double road_y = 0;
	if (!readNumberField(L, road_pos, "y", &road_y)) {
		cleanup();
		return false;
	}
	lua_getfield(L, work, "y");
	const bool y_ok =
			lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == road_y + 1.0;
	lua_pop(L, 1);
	if (!y_ok) {
		cleanup();
		return false;
	}
	double expected = 0;
	if (!readNumberField(L, managed_fields, "snow_road_expected", &expected)) {
		cleanup();
		return false;
	}
	if (numberOrZero(L, road, "param2") != expected) {
		cleanup();
		return false;
	}
	lua_getfield(L, site, "actor");
	const int actor = absoluteIndex(L, -1);
	callCoreResults(L, "is_protected", {road_pos, actor}, 1);
	const bool protected_actor = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (protected_actor) {
		cleanup();
		return false;
	}
	lua_pushliteral(L, "");
	const int empty_actor = absoluteIndex(L, -1);
	callCoreResults(L, "is_protected", {road_pos, empty_actor}, 1);
	const bool protected_public = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	cleanup();
	return !protected_public;
}

bool galleryPlanTargetMatches(lua_State *L, int api, int gallery, int plan_id, int work)
{
	if (!hasApiFunction(L, api, "gallery_plan_target_matches"))
		return false;
	gallery = absoluteIndex(L, gallery);
	plan_id = absoluteIndex(L, plan_id);
	work = absoluteIndex(L, work);
	callApiResults(L, api, "gallery_plan_target_matches", {gallery, plan_id, work}, 1);
	const bool matches = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return matches;
}

bool managedPlanValid(lua_State *L, int deps, int work, int area_id, int managed_fields,
		int site, int village)
{
	const int start = lua_gettop(L);
	auto cleanup = [&]() { lua_settop(L, start); };
	const bool grade = fieldTruthy(L, managed_fields, "grade_plan_id");
	lua_getfield(L, village, grade ? "grade_plan" : "room_extension");
	const int plan = absoluteIndex(L, -1);
	lua_getfield(L, managed_fields, grade ? "grade_plan_id" : "room_extension_id");
	const int expected = absoluteIndex(L, -1);
	if (!lua_toboolean(L, plan) || !lua_istable(L, plan)) {
		cleanup();
		return false;
	}
	if (!fieldEqualsValue(L, plan, "id", expected) ||
			!fieldEqualsField(L, plan, "actor", site, "actor")) {
		cleanup();
		return false;
	}
	if (!fieldTruthy(L, plan, "area")) {
		cleanup();
		return false;
	}
	lua_getfield(L, plan, "area");
	const int plan_area = absoluteIndex(L, -1);
	if (!lua_istable(L, plan_area) || !fieldEqualsValue(L, plan_area, "id", area_id)) {
		cleanup();
		return false;
	}
	lua_getfield(L, plan, "cuts");
	const int cuts = absoluteIndex(L, -1);
	if (lua_istable(L, cuts)) {
		for (std::size_t index = 1, count = lua_objlen(L, cuts); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, cuts, static_cast<lua_Integer>(index));
			const int cut = absoluteIndex(L, -1);
			bool matches = lua_istable(L, cut);
			if (matches) {
				lua_getfield(L, cut, "pos");
				const int cut_pos = absoluteIndex(L, -1);
				const bool same = samePositionValue(L, deps, cut_pos, work);
				lua_pop(L, 1);
				matches = same;
			}
			if (matches) {
				lua_getfield(L, cut, "expected");
				const int cut_expected = absoluteIndex(L, -1);
				bool expected_ok =
						lua_istable(L, cut_expected) &&
						fieldEqualsField(L, cut_expected, "name", site, "name");
				if (expected_ok) {
					lua_getfield(L, cut_expected, "param2");
					if (!lua_toboolean(L, -1)) {
						lua_pop(L, 1);
						lua_pushnumber(L, 0);
					}
					lua_getfield(L, site, "param2");
					expected_ok = luaValuesEqual(L, -1, -2);
					lua_pop(L, 2);
				}
				lua_pop(L, 1);
				matches = expected_ok;
			}
			lua_settop(L, loop_top);
			if (matches) {
				cleanup();
				return true;
			}
		}
	}
	cleanup();
	return false;
}

bool inspectResourceSite(
		lua_State *L, int api, int managed_fields, int *site_out, int *error_out)
{
	lua_pushnil(L);
	const int nil_argument = absoluteIndex(L, -1);
	bool interaction = false;
	if (managed_fields) {
		const std::string adapter = stringField(L, managed_fields, "managed_adapter");
		interaction = adapter == "quarry_descent_clearance" ||
					  adapter == "quarry_escape" || adapter == "stuck_path_cut";
	}
	if (interaction) {
		lua_getfield(L, api, "QUARRY_DESCENT_CLEARANCE_REACH");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	} else {
		lua_pushnil(L);
	}
	const int radius = absoluteIndex(L, -1);
	callApiResults(
			L, api, "inspect_resource_site", {1, 2, 3, 4, nil_argument, radius}, 2);
	*error_out = absoluteIndex(L, -1);
	*site_out = absoluteIndex(L, -2);
	return lua_toboolean(L, *site_out) != 0;
}

int pushGatherJob(lua_State *L, int deps, int work, int standing, int area_id, int site,
		int drop_name, int expected_name, int planned, int managed_fields,
		int gallery_plan_id, int assigned_resident)
{
	lua_createtable(L, 0, 24);
	const int job = absoluteIndex(L, -1);
	setStringField(L, job, "kind", "gather");
	setStringField(L, job, "role", "gatherer");
	setNumberField(L, job, "priority", 50);
	callApiResults(L, deps, "position", {standing}, 1);
	lua_setfield(L, job, "target");
	callApiResults(L, deps, "position", {work}, 1);
	lua_setfield(L, job, "work_pos");
	lua_pushvalue(L, area_id);
	lua_setfield(L, job, "area_id");
	lua_createtable(L, 0, 2);
	const int expected = absoluteIndex(L, -1);
	copyField(L, site, "name", expected);
	copyField(L, site, "param2", expected);
	lua_setfield(L, job, "expected");
	copyField(L, site, "actor", job);
	double reach = 1;
	if (managed_fields) {
		const std::string adapter = stringField(L, managed_fields, "managed_adapter");
		if (adapter == "quarry_descent_clearance" || adapter == "quarry_escape")
			reach = 2;
	}
	setNumberField(L, job, "reach", reach);
	lua_pushboolean(L, truthyValue(L, planned) ? 1 : 0);
	lua_setfield(L, job, "planned");
	if (truthyValue(L, drop_name))
		lua_pushvalue(L, absoluteIndex(L, drop_name));
	else
		lua_pushvalue(L, absoluteIndex(L, expected_name));
	lua_setfield(L, job, "drop_name");
	if (managed_fields) {
		lua_getfield(L, managed_fields, "priority");
		if (lua_toboolean(L, -1))
			lua_setfield(L, job, "priority");
		else
			lua_pop(L, 1);
		copyNamedFields(L, managed_fields, job,
				{"managed_adapter", "role", "sapling_name", "grade_plan_id",
						"room_extension_id", "tree_key", "tree_base", "tree_cells",
						"sapling_reservation", "crop_node", "soil_node", "field_soil",
						"snow_road_pos", "snow_road_expected", "path_repair_hole",
						"path_repair_stock_target", "quarry_escape_hole", "stuck_from",
						"stuck_target", "stuck_detour", "stuck_depth"});
	}
	lua_pushvalue(L, absoluteIndex(L, gallery_plan_id));
	lua_setfield(L, job, "gallery_plan_id");
	lua_pushvalue(L, absoluteIndex(L, assigned_resident));
	lua_setfield(L, job, "resident");
	return job;
}

int queueGather(lua_State *L)
{
	const int deps = lua_upvalueindex(1);
	const int api = lua_upvalueindex(2);
	luaL_checkstack(L, 64, "gather jobs");
	ensureArguments(L, 10);
	if (!isNilValue(L, 10)) {
		if (!truthyValue(L, 9) || !validIdValue(L, deps, 10))
			return pushNilMessage(L, "invalid gallery worker assignment");
	}
	if (!isNilValue(L, 6) && lua_type(L, 6) != LUA_TBOOLEAN)
		return pushNilMessage(L, "invalid planned flag");
	if (!isNilValue(L, 9) && (!validIdValue(L, deps, 9) || !isNilValue(L, 8)))
		return pushNilMessage(L, "invalid gallery plan metadata");
	if (!isNilValue(L, 7)) {
		std::string drop_name;
		if (!rawString(L, 7, &drop_name) || drop_name.size() > 128 ||
				!resourceName(drop_name))
			return pushNilMessage(L, "invalid drop name");
	}
	std::string expected_name;
	if (!rawString(L, 5, &expected_name) || !resourceName(expected_name))
		return pushNilMessage(L, "invalid resource name");
	int managed_fields = 0;
	if (!isNilValue(L, 8)) {
		if (!lua_istable(L, 8))
			return pushNilMessage(L, "invalid managed gather metadata");
		std::string adapter;
		if (!fieldString(L, 8, "adapter", &adapter) || !allowedAdapter(adapter))
			return pushNilMessage(L, "invalid managed gather metadata");
		if (!fieldValidId(L, deps, 8, "role"))
			return pushNilMessage(L, "invalid managed gather metadata");
		if (adapterNeedsSeed(adapter)) {
			std::string seed;
			if (!fieldString(L, 8, "seed", &seed) || seed.size() > 128 ||
					!resourceName(seed))
				return pushNilMessage(L, "invalid managed gather metadata");
		}
		lua_getfield(L, 8, "priority");
		if (!lua_isnil(L, -1)) {
			const bool priority_ok = lua_type(L, -1) == LUA_TNUMBER &&
									 integerInRange(lua_tonumber(L, -1), 0, 100);
			lua_pop(L, 1);
			if (!priority_ok)
				return pushNilMessage(L, "invalid managed gather priority");
		} else {
			lua_pop(L, 1);
		}
		lua_createtable(L, 0, 8);
		managed_fields = absoluteIndex(L, -1);
		const std::string error =
				populateManagedFields(L, deps, 8, adapter, managed_fields);
		if (!error.empty())
			return pushNilMessage(L, error);
	}
	int site = 0, site_error = 0;
	if (!inspectResourceSite(L, api, managed_fields, &site, &site_error))
		return pushNilValueMessage(L, site_error);
	lua_getfield(L, site, "name");
	const bool name_matches = luaValuesEqual(L, -1, 5);
	lua_pop(L, 1);
	if (!name_matches)
		return pushNilMessage(L, "resource changed");
	if (managed_fields) {
		const std::string adapter = stringField(L, managed_fields, "managed_adapter");
		if (adapter == "snow" && !snowRoadValid(L, deps, api, 3, managed_fields, site))
			return pushNilMessage(L, "snow road changed");
	}
	const bool gallery_plan = truthyValue(L, 9);
	const bool plan_fields = managed_fields &&
							 (fieldTruthy(L, managed_fields, "grade_plan_id") ||
									 fieldTruthy(L, managed_fields, "room_extension_id"));
	if (!gallery_plan && !plan_fields) {
		const int job =
				pushGatherJob(L, deps, 3, 4, 2, site, 7, 5, 6, managed_fields, 9, 10);
		lua_pushliteral(L, "work_pos");
		const int work_pos_key = absoluteIndex(L, -1);
		lua_getfield(L, job, "work_pos");
		const int work_pos_value = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_append_job_unique",
				{1, job, work_pos_key, work_pos_value}, 2);
		const int append_error = absoluteIndex(L, -1);
		const int id = absoluteIndex(L, -2);
		if (!lua_toboolean(L, id))
			return pushNilFallbackMessage(L, append_error, "job limit reached");
		lua_pushvalue(L, id);
		return 1;
	}
	callApiResults(L, deps, "load", {1}, 2);
	const int load_error = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village))
		return pushNilValueMessage(L, load_error);
	if (gallery_plan) {
		lua_getfield(L, village, "quarry_gallery");
		const int gallery = absoluteIndex(L, -1);
		if (!galleryPlanTargetMatches(L, api, gallery, 9, 3))
			return pushNilMessage(L, "gallery mining plan changed");
	}
	if (plan_fields && !managedPlanValid(L, deps, 3, 2, managed_fields, site, village))
		return pushNilMessage(L, "managed work plan changed");
	lua_getfield(L, village, "jobs");
	const int jobs = absoluteIndex(L, -1);
	if (lua_istable(L, jobs)) {
		for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
			const int queued = absoluteIndex(L, -1);
			bool same = false;
			if (lua_istable(L, queued) && fieldTruthy(L, queued, "work_pos")) {
				lua_getfield(L, queued, "work_pos");
				const int queued_work = absoluteIndex(L, -1);
				same = samePositionValue(L, deps, queued_work, 3);
				lua_pop(L, 1);
			}
			lua_settop(L, loop_top);
			if (same)
				return pushNilMessage(L, "resource already queued");
		}
	}
	double max_jobs = 0;
	lua_getfield(L, deps, "MAX_JOBS");
	if (lua_type(L, -1) == LUA_TNUMBER)
		max_jobs = lua_tonumber(L, -1);
	lua_pop(L, 1);
	double next_job = 0;
	readNumberField(L, village, "next_job", &next_job);
	const double job_count = lua_istable(L, jobs) ? lua_objlen(L, jobs) : 0;
	if (job_count >= max_jobs || next_job > 2147483647.0)
		return pushNilMessage(L, "job limit reached");
	const int job = pushGatherJob(L, deps, 3, 4, 2, site, 7, 5, 6, managed_fields, 9, 10);
	lua_getfield(L, village, "next_job");
	lua_setfield(L, job, "id");
	setNumberField(L, village, "next_job", next_job + 1);
	const int old_count =
			lua_istable(L, jobs) ? static_cast<int>(lua_objlen(L, jobs)) : 0;
	lua_pushvalue(L, job);
	lua_rawseti(L, jobs, old_count + 1);
	callApiResults(L, deps, "save", {village}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved) {
		lua_pushnil(L);
		lua_rawseti(L, jobs, old_count + 1);
		lua_getfield(L, job, "id");
		lua_setfield(L, village, "next_job");
		return pushNilMessage(L, "village storage unavailable");
	}
	lua_getfield(L, job, "id");
	return 1;
}

int updateGatherPriorities(lua_State *L)
{
	const int deps = lua_upvalueindex(1);
	ensureArguments(L, 3);
	if (lua_type(L, 2) != LUA_TSTRING || !validIdValue(L, deps, 2) || !lua_istable(L, 3))
		return pushFalseMessage(L, "invalid gather priority update");
	callCoreResults(L, "native_village_store_update_gather_priorities", {1, 2, 3}, 2);
	const int error = absoluteIndex(L, -1);
	const int ok = absoluteIndex(L, -2);
	if (!lua_toboolean(L, ok))
		return pushFalseValueMessage(L, error, "failed to save gather priorities");
	lua_pushboolean(L, 1);
	return 1;
}

int refreshNeedPriorities(lua_State *L)
{
	const int deps = lua_upvalueindex(1);
	const int api = lua_upvalueindex(2);
	luaL_checkstack(L, 64, "gather jobs");
	ensureArguments(L, 2);
	if (lua_type(L, 2) != LUA_TSTRING)
		return pushFalseMessage(L, "invalid stock actor");
	callApiResults(L, api, "get_stock_shortages", {1, 2}, 2);
	const int stock_error = absoluteIndex(L, -1);
	const int shortages = absoluteIndex(L, -2);
	if (!lua_istable(L, shortages))
		return pushFalseValueMessage(L, stock_error, "invalid stock shortage summary");
	lua_getfield(L, api, "_meal_values");
	const int meal_values_argument = absoluteIndex(L, -1);
	callApiResults(L, api, "get_food_reserve", {1, 2, meal_values_argument, 3}, 1);
	const int meals = absoluteIndex(L, -1);
	callApiResults(L, deps, "expire", {1}, 1);
	const int active = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int leased = absoluteIndex(L, -1);
	if (lua_istable(L, active)) {
		lua_pushnil(L);
		while (lua_next(L, active) != 0) {
			const int value_top = lua_gettop(L);
			const int key = absoluteIndex(L, value_top - 1);
			rawArrayAppend(L, leased, key);
			lua_settop(L, value_top - 1);
		}
	}
	lua_createtable(L, 0, 8);
	const int urgency = absoluteIndex(L, -1);
	if (lua_istable(L, shortages)) {
		for (std::size_t index = 1, count = lua_objlen(L, shortages); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, shortages, static_cast<lua_Integer>(index));
			const int shortage = absoluteIndex(L, -1);
			if (lua_istable(L, shortage)) {
				std::string name;
				if (fieldString(L, shortage, "name", &name)) {
					callApiResults(L, api, "unmet_stock_count", {shortage}, 1);
					const double unmet = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
					lua_pop(L, 1);
					double desired = nonnegativeNumberField(L, shortage, "desired");
					if (desired < 1.0)
						desired = std::max(1.0, unmet);
					double priority = 15.0;
					if (unmet > 0.0)
						priority = std::min(100.0,
								30.0 + std::ceil(70.0 * std::min(1.0, unmet / desired)));
					if (hasApiFunction(L, api, "is_food_resource")) {
						lua_pushlstring(L, name.data(), name.size());
						const int name_value = absoluteIndex(L, -1);
						callApiResults(L, api, "is_food_resource", {name_value}, 1);
						const bool is_food = lua_toboolean(L, -1) != 0;
						lua_pop(L, 1);
						if (!is_food)
							priority = std::min(80.0, priority);
					}
					lua_pushlstring(L, name.data(), name.size());
					lua_pushnumber(L, priority);
					lua_settable(L, urgency);
				}
			}
			lua_settop(L, loop_top);
		}
	}
	if (lua_istable(L, meals)) {
		lua_getfield(L, meals, "reliable");
		const bool reliable = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
		lua_pop(L, 1);
		double daily_budget = 0, meal_count = 0;
		const bool daily_ok = readNumberField(L, meals, "daily_budget", &daily_budget) &&
							  std::isfinite(daily_budget) && daily_budget >= 0.0;
		const bool meals_ok = readNumberField(L, meals, "meals", &meal_count) &&
							  std::isfinite(meal_count) && meal_count >= 0.0;
		if (reliable && daily_ok && meals_ok) {
			const double daily = std::max(1.0, daily_budget);
			const double growth =
					(std::max(0.0, nonnegativeNumberField(L, meals, "residents")) + 1.0) *
					3.0;
			const double needed = std::max(daily, growth);
			const double deficit = std::max(0.0, needed - meal_count);
			double priority = 20.0;
			if (deficit > 0.0)
				priority = std::min(
						100.0, 96.0 + std::ceil(4.0 * std::min(1.0, deficit / needed)));
			setNumberField(L, urgency, "__food", priority);
		}
	}
	lua_createtable(L, 0, 0);
	const int food_tools = absoluteIndex(L, -1);
	if (hasApiFunction(L, api, "is_farming_hoe")) {
		lua_getglobal(L, "core");
		const int core = absoluteIndex(L, -1);
		lua_getfield(L, core, "registered_items");
		const int items = absoluteIndex(L, -1);
		if (lua_istable(L, items)) {
			lua_pushnil(L);
			while (lua_next(L, items) != 0) {
				const int value_top = lua_gettop(L);
				const int key = absoluteIndex(L, value_top - 1);
				callApiResults(L, api, "is_farming_hoe", {key}, 1);
				const bool hoe = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (hoe) {
					lua_pushvalue(L, key);
					lua_pushboolean(L, 1);
					lua_settable(L, food_tools);
				}
				lua_settop(L, value_top - 1);
			}
		}
	}
	lua_getfield(L, api, "_meal_values");
	int call_meal_values = 0;
	if (lua_toboolean(L, -1)) {
		call_meal_values = absoluteIndex(L, -1);
	} else {
		lua_pop(L, 1);
		lua_createtable(L, 0, 0);
		call_meal_values = absoluteIndex(L, -1);
	}
	callCoreResults(L, "native_village_store_refresh_need_priorities",
			{1, urgency, leased, food_tools, call_meal_values}, 2);
	const int error = absoluteIndex(L, -1);
	const int ok = absoluteIndex(L, -2);
	if (!lua_toboolean(L, ok))
		return pushFalseValueMessage(L, error, "failed to save village need priorities");
	lua_pushboolean(L, 1);
	return 1;
}

bool hasJobLease(lua_State *L, int api)
{
	callApiResults(L, api, "has_job_lease", {1, 2, 3, 4}, 1);
	const bool held = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return held;
}

int checkGatherJob(lua_State *L)
{
	const int api = lua_upvalueindex(2);
	luaL_checkstack(L, 32, "gather jobs");
	ensureArguments(L, 4);
	if (!hasJobLease(L, api))
		return pushNilMessage(L, "lease not held");
	callCoreResults(L, "native_village_store_job", {1, 3}, 1);
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !lua_istable(L, job) ||
			stringField(L, job, "kind") != "gather")
		return pushNilMessage(L, "gather job unavailable");
	lua_getfield(L, job, "area_id");
	const int job_area = absoluteIndex(L, -1);
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	lua_getfield(L, job, "target");
	const int target = absoluteIndex(L, -1);
	lua_getfield(L, job, "expected");
	const int expected = absoluteIndex(L, -1);
	const std::string adapter = stringField(L, job, "managed_adapter");
	if (adapter == "quarry_descent_clearance" || adapter == "quarry_escape") {
		lua_getfield(L, api, "QUARRY_DESCENT_CLEARANCE_REACH");
		if (!lua_toboolean(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	} else {
		lua_pushnil(L);
	}
	const int radius = absoluteIndex(L, -1);
	callApiResults(L, api, "inspect_resource_site",
			{1, job_area, work_pos, target, expected, radius}, 2);
	const int site_error = absoluteIndex(L, -1);
	const int site = absoluteIndex(L, -2);
	if (!lua_toboolean(L, site))
		return pushNilValueMessage(L, site_error);
	if (!fieldEqualsField(L, site, "actor", job, "actor"))
		return pushNilMessage(L, "area policy changed");
	if (fieldTruthy(L, job, "gallery_plan_id")) {
		lua_pushliteral(L, "quarry_gallery");
		const int gallery_field = absoluteIndex(L, -1);
		callCoreResults(L, "native_village_store_field", {1, gallery_field}, 1);
		const int gallery = absoluteIndex(L, -1);
		lua_getfield(L, job, "gallery_plan_id");
		const int plan_id = absoluteIndex(L, -1);
		if (!galleryPlanTargetMatches(L, api, gallery, plan_id, work_pos))
			return pushNilMessage(L, "gallery mining plan changed");
	}
	callApiResults(L, api, "get_active_resident", {1, 2}, 1);
	const int object = absoluteIndex(L, -1);
	lua_pushnil(L);
	if (lua_toboolean(L, object)) {
		lua_pop(L, 1);
		if (callMethod(L, object, "get_pos", {}, 1)) {
			if (!lua_toboolean(L, -1)) {
				lua_pop(L, 1);
				lua_pushnil(L);
			}
		} else {
			lua_pushnil(L);
		}
	}
	if (!lua_toboolean(L, -1))
		return pushNilMessage(L, "resident is not active");
	double px = 0, py = 0, pz = 0;
	if (!readNumberField(L, -1, "x", &px) || !readNumberField(L, -1, "y", &py) ||
			!readNumberField(L, -1, "z", &pz))
		return pushNilMessage(L, "resident is not active");
	double wx = 0, wy = 0, wz = 0;
	if (!readNumberField(L, work_pos, "x", &wx) ||
			!readNumberField(L, work_pos, "y", &wy) ||
			!readNumberField(L, work_pos, "z", &wz))
		return pushNilMessage(L, "resident is not active");
	double dx = px - wx, dy = py - wy, dz = pz - wz;
	if (adapter == "lumber" && dy < 0.0)
		dy = std::min(0.0, dy + 1.0);
	if (dx * dx + dy * dy + dz * dz > 6.25)
		return pushNilMessage(L, "resident out of reach");
	lua_pushvalue(L, job);
	return 1;
}

int cancelGalleryGatherJob(lua_State *L)
{
	const int deps = lua_upvalueindex(1);
	const int api = lua_upvalueindex(2);
	ensureArguments(L, 2);
	if (lua_type(L, 2) != LUA_TSTRING)
		return pushFalseMessage(L, "invalid gallery plan id");
	lua_pushliteral(L, "gallery_plan_id");
	const int field = absoluteIndex(L, -1);
	lua_pushliteral(L, "harvest_phase");
	const int preserve = absoluteIndex(L, -1);
	callCoreResults(
			L, "native_village_store_remove_jobs_by_field", {1, field, 2, preserve}, 2);
	const int error = absoluteIndex(L, -1);
	const int removed = absoluteIndex(L, -2);
	if (!lua_toboolean(L, removed)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, error);
		return 2;
	}
	callApiResults(L, deps, "expire", {1}, 1);
	const int active = absoluteIndex(L, -1);
	if (lua_istable(L, removed) && lua_istable(L, active)) {
		for (std::size_t index = 1, count = lua_objlen(L, removed); index <= count;
				++index) {
			const int loop_top = lua_gettop(L);
			lua_rawgeti(L, removed, static_cast<lua_Integer>(index));
			const int job_id = absoluteIndex(L, -1);
			lua_pushvalue(L, job_id);
			lua_gettable(L, active);
			const int lease = absoluteIndex(L, -1);
			if (lua_toboolean(L, lease) && lua_istable(L, lease)) {
				lua_getfield(L, lease, "resident");
				const int resident = absoluteIndex(L, -1);
				lua_getfield(L, lease, "token");
				const int token = absoluteIndex(L, -1);
				callApiResults(L, api, "release", {1, resident, job_id, token}, 2);
				const int release_error = absoluteIndex(L, -1);
				const int released = absoluteIndex(L, -2);
				if (!lua_toboolean(L, released)) {
					const std::string message =
							"[fm_villagers] event=gallery_cancel_release_failed village=" +
							luaValueString(L, 1) + " job=" + luaValueString(L, job_id) +
							" reason=" + luaValueString(L, release_error);
					lua_pushliteral(L, "warning");
					const int warning = absoluteIndex(L, -1);
					lua_pushlstring(L, message.data(), message.size());
					const int message_index = absoluteIndex(L, -1);
					callCoreResults(L, "log", {warning, message_index}, 0);
				}
			}
			lua_settop(L, loop_top);
		}
	}
	lua_pushboolean(L, 1);
	return 1;
}

int getClaimedGatherJob(lua_State *L)
{
	const int api = lua_upvalueindex(2);
	ensureArguments(L, 4);
	if (!hasJobLease(L, api))
		return pushNilMessage(L, "lease not held");
	callCoreResults(L, "native_village_store_job", {1, 3}, 1);
	const int job = absoluteIndex(L, -1);
	if (lua_toboolean(L, job) && lua_istable(L, job) &&
			stringField(L, job, "kind") == "gather")
		return 1;
	lua_pushnil(L);
	lua_pushliteral(L, "gather job unavailable");
	return 2;
}

int prepareGatherHarvest(lua_State *L)
{
	const int api = lua_upvalueindex(2);
	luaL_checkstack(L, 32, "gather jobs");
	ensureArguments(L, 4);
	callApiResults(L, api, "check_gather_job", {1, 2, 3, 4}, 2);
	const int check_error = absoluteIndex(L, -1);
	const int checked = absoluteIndex(L, -2);
	if (!lua_toboolean(L, checked)) {
		lua_pushboolean(L, 0);
		lua_pushvalue(L, check_error);
		return 2;
	}
	callCoreResults(L, "native_village_store_resident_carry", {1, 2}, 1);
	const int carry = absoluteIndex(L, -1);
	if (!lua_toboolean(L, carry) || !lua_istable(L, carry))
		return pushFalseMessage(L, "resident carrying or reconciling another item");
	if (fieldTruthy(L, carry, "transfer"))
		return pushFalseMessage(L, "resident carrying or reconciling another item");
	lua_getfield(L, carry, "stack");
	const bool empty_stack = !lua_toboolean(L, -1) ||
							 (lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0);
	lua_pop(L, 1);
	if (!empty_stack)
		return pushFalseMessage(L, "resident carrying or reconciling another item");
	if (fieldTruthy(L, checked, "gallery_plan_id")) {
		lua_createtable(L, 8, 0);
		const int fields = absoluteIndex(L, -1);
		const char *names[8] = {"resource_areas", "quarry_gallery", "projects", "sectors",
				"sector_approach_bounds", "boundary", "meeting", "stockpile"};
		for (int index = 0; index < 8; ++index) {
			lua_pushstring(L, names[index]);
			lua_rawseti(L, fields, index + 1);
		}
		callCoreResults(L, "native_village_store_fields", {1, fields}, 1);
		const int village = absoluteIndex(L, -1);
		if (!lua_toboolean(L, village))
			return pushFalseMessage(L, "village record unavailable");
		callApiResults(L, api, "get_active_resident", {1, 2}, 1);
		const int object = absoluteIndex(L, -1);
		int worker_position = 0;
		if (lua_toboolean(L, object) && callMethod(L, object, "get_pos", {}, 1)) {
			worker_position = absoluteIndex(L, -1);
			if (!lua_toboolean(L, worker_position)) {
				lua_pop(L, 1);
				lua_pushnil(L);
				worker_position = absoluteIndex(L, -1);
			}
		} else {
			lua_pushnil(L);
			worker_position = absoluteIndex(L, -1);
		}
		if (!lua_toboolean(L, worker_position) ||
				!hasApiFunction(L, api, "gallery_plan_access_valid")) {
			return pushFalseMessage(L, "gallery return route is no longer reachable");
		}
		lua_getfield(L, village, "quarry_gallery");
		const int gallery = absoluteIndex(L, -1);
		lua_getfield(L, checked, "target");
		const int target = absoluteIndex(L, -1);
		callApiResults(L, api, "gallery_plan_access_valid",
				{village, gallery, target, worker_position}, 1);
		const bool access = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!access)
			return pushFalseMessage(L, "gallery return route is no longer reachable");
	}
	lua_createtable(L, 1, 0);
	const int fields = absoluteIndex(L, -1);
	lua_pushliteral(L, "harvest_phase");
	lua_rawseti(L, fields, 1);
	callCoreResults(L, "native_village_store_job_fields", {1, 3, fields}, 1);
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !lua_istable(L, job))
		return pushFalseMessage(L, "job unavailable");
	if (fieldTruthy(L, job, "harvest_phase"))
		return pushFalseMessage(L, "harvest already started");
	lua_createtable(L, 0, 3);
	const int update = absoluteIndex(L, -1);
	setStringField(L, update, "harvest_phase", "prepared");
	lua_pushvalue(L, 2);
	lua_setfield(L, update, "harvest_resident");
	lua_pushvalue(L, 2);
	lua_setfield(L, update, "resident");
	callCoreResults(L, "native_village_store_set_job_fields", {1, 3, update}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	if (!saved)
		return pushFalseMessage(L, "could not save harvest intent");
	lua_pushboolean(L, 1);
	return 1;
}

int finishGatherHarvest(lua_State *L)
{
	const int api = lua_upvalueindex(2);
	luaL_checkstack(L, 32, "gather jobs");
	ensureArguments(L, 5);
	if (!hasJobLease(L, api))
		return pushFalseMessage(L, "lease not held");
	if (lua_type(L, 5) != LUA_TSTRING || lua_objlen(L, 5) > 128)
		return pushFalseMessage(L, "invalid source");
	lua_createtable(L, 5, 0);
	const int fields = absoluteIndex(L, -1);
	const char *names[5] = {
			"kind", "harvest_phase", "harvest_resident", "work_pos", "expected"};
	for (int index = 0; index < 5; ++index) {
		lua_pushstring(L, names[index]);
		lua_rawseti(L, fields, index + 1);
	}
	callCoreResults(L, "native_village_store_job_fields", {1, 3, fields}, 1);
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !lua_istable(L, job) ||
			stringField(L, job, "kind") != "gather" ||
			stringField(L, job, "harvest_phase") != "prepared" ||
			!fieldEqualsValue(L, job, "harvest_resident", 2))
		return pushFalseMessage(L, "harvest intent unavailable");
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	callApiResults(L, api, "is_safe_node_position", {work_pos}, 1);
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!safe)
		return pushFalseMessage(L, "worksite outside node API range");
	callCoreResults(L, "get_node_or_nil", {work_pos}, 1);
	const int node = absoluteIndex(L, -1);
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return pushFalseMessage(L, "harvest not confirmed");
	const std::string node_name = stringField(L, node, "name");
	if (node_name == "ignore")
		return pushFalseMessage(L, "harvest not confirmed");
	lua_getfield(L, job, "expected");
	const int expected = absoluteIndex(L, -1);
	if (lua_istable(L, expected)) {
		bool unchanged = fieldEqualsField(L, node, "name", expected, "name");
		if (unchanged) {
			lua_getfield(L, expected, "param2");
			const double expected_param2 =
					lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
			const bool expected_number = lua_type(L, -1) == LUA_TNUMBER;
			lua_pop(L, 1);
			unchanged =
					expected_number && numberOrZero(L, node, "param2") == expected_param2;
		}
		if (unchanged)
			return pushFalseMessage(L, "harvest not confirmed");
	}
	lua_createtable(L, 0, 2);
	const int update = absoluteIndex(L, -1);
	setStringField(L, update, "harvest_phase", "harvested");
	lua_pushvalue(L, 5);
	lua_setfield(L, update, "source_guid");
	callCoreResults(L, "native_village_store_set_job_fields", {1, 3, update}, 1);
	const bool saved = lua_toboolean(L, -1) != 0;
	if (!saved)
		return pushFalseMessage(L, "harvest found but village state could not be saved");
	lua_getfield(L, api, "_track_harvest_drop");
	const bool track = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (track)
		callApiResults(L, api, "_track_harvest_drop", {1, 3, 5}, 0);
	lua_pushboolean(L, 1);
	return 1;
}

int resetMissingGatherDrop(lua_State *L)
{
	const int api = lua_upvalueindex(2);
	luaL_checkstack(L, 32, "gather jobs");
	ensureArguments(L, 5);
	if (!hasJobLease(L, api))
		return pushFalseMessage(L, "lease not held");
	lua_createtable(L, 5, 0);
	const int fields = absoluteIndex(L, -1);
	const char *names[5] = {
			"kind", "harvest_phase", "source_guid", "work_pos", "expected"};
	for (int index = 0; index < 5; ++index) {
		lua_pushstring(L, names[index]);
		lua_rawseti(L, fields, index + 1);
	}
	callCoreResults(L, "native_village_store_job_fields", {1, 3, fields}, 1);
	const int job = absoluteIndex(L, -1);
	if (!lua_toboolean(L, job) || !lua_istable(L, job) ||
			stringField(L, job, "kind") != "gather" ||
			stringField(L, job, "harvest_phase") != "harvested" ||
			!fieldEqualsValue(L, job, "source_guid", 5))
		return pushFalseMessage(L, "harvested gather job unavailable");
	lua_getfield(L, job, "work_pos");
	const int work_pos = absoluteIndex(L, -1);
	callApiResults(L, api, "is_safe_node_position", {work_pos}, 1);
	const bool safe = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!safe)
		return pushFalseMessage(L, "worksite outside node API range");
	callCoreResults(L, "get_node_or_nil", {work_pos}, 1);
	const int node = absoluteIndex(L, -1);
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return pushFalseMessage(L, "worksite unavailable");
	const std::string node_name = stringField(L, node, "name");
	if (node_name == "ignore")
		return pushFalseMessage(L, "worksite unavailable");
	lua_getfield(L, job, "expected");
	const int expected = absoluteIndex(L, -1);
	const bool same_name = lua_istable(L, expected) &&
						   fieldEqualsField(L, node, "name", expected, "name");
	const bool same_param2 =
			lua_istable(L, expected) &&
			numberOrZero(L, node, "param2") == numberOrZero(L, expected, "param2");
	if (!same_name || !same_param2)
		return pushFalseMessage(L, "resource already changed");
	lua_createtable(L, 4, 0);
	const int clear = absoluteIndex(L, -1);
	const char *clear_names[4] = {
			"harvest_phase", "harvest_resident", "source_guid", "resident"};
	for (int index = 0; index < 4; ++index) {
		lua_pushstring(L, clear_names[index]);
		lua_rawseti(L, clear, index + 1);
	}
	callCoreResults(L, "native_village_store_clear_job_fields", {1, 3, clear}, 1);
	const bool cleared = lua_toboolean(L, -1) != 0;
	if (!cleared)
		return pushFalseMessage(L, "could not save missing-drop recovery");
	lua_pushboolean(L, 1);
	return 1;
}

void setClosureField(lua_State *L, int api, const char *name, lua_CFunction fn,
		std::initializer_list<int> upvalues)
{
	for (int value : upvalues)
		lua_pushvalue(L, value);
	lua_pushcclosure(L, fn, static_cast<int>(upvalues.size()));
	lua_setfield(L, api, name);
}

} // namespace

int ModApiFmMob::l_native_village_register_gather_jobs_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int deps = 1;
	lua_getfield(L, deps, "api");
	const int api = absoluteIndex(L, -1);
	if (!lua_istable(L, api))
		return 0;
	setClosureField(L, api, "queue_gather", queueGather, {deps, api});
	setClosureField(
			L, api, "update_gather_priorities", updateGatherPriorities, {deps, api});
	setClosureField(
			L, api, "refresh_need_priorities", refreshNeedPriorities, {deps, api});
	setClosureField(L, api, "check_gather_job", checkGatherJob, {deps, api});
	setClosureField(
			L, api, "cancel_gallery_gather_job", cancelGalleryGatherJob, {deps, api});
	setClosureField(L, api, "get_claimed_gather_job", getClaimedGatherJob, {deps, api});
	setClosureField(L, api, "prepare_gather_harvest", prepareGatherHarvest, {deps, api});
	setClosureField(L, api, "finish_gather_harvest", finishGatherHarvest, {deps, api});
	setClosureField(
			L, api, "reset_missing_gather_drop", resetMissingGatherDrop, {deps, api});
	return 0;
}
