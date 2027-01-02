// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string valueString(lua_State *L, int index)
{
	if (index < 0 && index > LUA_REGISTRYINDEX)
		index = lua_gettop(L) + index + 1;
	const int type = lua_type(L, index);
	if (type == LUA_TSTRING || type == LUA_TNUMBER) {
		const char *value = lua_tostring(L, index);
		return value ? value : "nil";
	}
	if (type == LUA_TBOOLEAN)
		return lua_toboolean(L, index) ? "true" : "false";
	if (type == LUA_TNIL)
		return "nil";
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, index);
	lua_call(L, 1, 1);
	const char *value = lua_tostring(L, -1);
	const std::string result = value ? value : "nil";
	lua_pop(L, 1);
	return result;
}

std::string fieldString(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const std::string result = valueString(L, -1);
	lua_pop(L, 1);
	return result;
}

std::string fieldStringOr(lua_State *L, int table, const char *name, const char *fallback)
{
	lua_getfield(L, table, name);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return fallback;
	}
	const std::string result = valueString(L, -1);
	lua_pop(L, 1);
	return result;
}

void pushVillageFields(lua_State *L, const std::string &village_id)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	lua_pushlstring(L, village_id.data(), village_id.size());
	lua_createtable(L, 2, 0);
	lua_pushliteral(L, "goals");
	lua_rawseti(L, -2, 1);
	lua_pushliteral(L, "id");
	lua_rawseti(L, -2, 2);
	lua_call(L, 2, 1);
}

void ensureSectorGoals(lua_State *L, const std::string &village_id)
{
	lua_getfield(L, lua_upvalueindex(1), "_sector_goal_data");
	lua_getfield(L, -1, "ensure_all");
	lua_remove(L, -2);
	lua_pushlstring(L, village_id.data(), village_id.size());
	lua_call(L, 1, 0);
}

std::vector<std::string> goalKeys(lua_State *L, int village)
{
	std::vector<std::string> keys;
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return keys;
	}
	const int goals = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, goals) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING)
			keys.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	std::sort(keys.begin(), keys.end());
	return keys;
}

std::string joinLines(const std::vector<std::string> &lines)
{
	std::string result;
	for (size_t i = 0; i < lines.size(); ++i) {
		if (i)
			result.push_back('\n');
		result += lines[i];
	}
	return result;
}

std::vector<std::string> listPage(lua_State *L, int village, int page)
{
	const std::vector<std::string> keys = goalKeys(L, village);
	if (keys.empty())
		return {"No saved goal trees."};
	const int64_t first = static_cast<int64_t>(page - 1) * 8;
	std::vector<std::string> lines;
	lines.push_back("Goals: page " + std::to_string(page) + ", " +
					std::to_string(keys.size()) + " saved");
	for (int64_t index = first;
			index < static_cast<int64_t>(keys.size()) && index < first + 8; ++index) {
		const std::string &key = keys[static_cast<size_t>(index)];
		lua_getfield(L, village, "goals");
		lua_getfield(L, -1, key.c_str());
		const int goal = lua_gettop(L);
		lines.push_back(key + " [" + fieldString(L, goal, "phase") + "] " +
						fieldStringOr(L, goal, "blocker", "no current blocker"));
		lua_pop(L, 2);
	}
	if (first + 8 < static_cast<int64_t>(keys.size()))
		lines.push_back("Use /village_goal <village> - " + std::to_string(page + 1));
	return lines;
}

std::string stepBlocker(lua_State *L, int step)
{
	lua_getfield(L, step, "status");
	const std::string status = valueString(L, -1);
	const bool complete = status == "complete";
	lua_pop(L, 1);
	if (!complete) {
		lua_getfield(L, step, "blocker");
		if (!lua_isnil(L, -1) && lua_toboolean(L, -1)) {
			const std::string blocker = valueString(L, -1);
			lua_pop(L, 1);
			return blocker;
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, step, "receipt");
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return status;
	}
	const int receipt = lua_gettop(L);
	std::string detail;
	lua_getfield(L, receipt, "project");
	if (!lua_isnil(L, -1) && lua_toboolean(L, -1)) {
		detail = " project=" + valueString(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
		lua_getfield(L, receipt, "count");
		if (!lua_isnil(L, -1) && lua_toboolean(L, -1))
			detail = " count=" + valueString(L, -1);
		lua_pop(L, 1);
	}
	const std::string kind = fieldString(L, receipt, "kind");
	lua_pop(L, 1);
	return status + " (" + kind + detail + ")";
}

std::string dependencies(lua_State *L, int step)
{
	lua_getfield(L, step, "depends_on");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	const int table = lua_gettop(L);
	lua_pushnil(L);
	const bool has_dependencies = lua_next(L, table) != 0;
	if (has_dependencies) {
		lua_pop(L, 2);
	} else {
		lua_pop(L, 1);
		return {};
	}
	std::string result = " depends=";
	const size_t count = lua_objlen(L, table);
	for (size_t i = 1; i <= count; ++i) {
		if (i > 1)
			result.push_back(',');
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		result += valueString(L, -1);
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	return result;
}

bool parseNumber(const std::string &value, double &number)
{
	char *end = nullptr;
	number = std::strtod(value.c_str(), &end);
	return end != value.c_str() && *end == '\0' && std::isfinite(number);
}

int pageNumber(const std::string &value, int fallback)
{
	double number = 0;
	if (!parseNumber(value, number) || number < 1 || std::floor(number) != number)
		return fallback;
	return static_cast<int>(std::min(number, 1000000000.0));
}

void pushCommandResult(lua_State *L, bool ok, const std::string &message)
{
	lua_pushboolean(L, ok);
	lua_pushlstring(L, message.data(), message.size());
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_register_goal_command(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "_sector_goal_data");
	luaL_checktype(L, -1, LUA_TTABLE);
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_chatcommand");
	lua_remove(L, -2);
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pushliteral(L, "village_goal");
	lua_createtable(L, 0, 4);
	lua_pushliteral(L, "<village> [sector-id|goal-key|-|<page>] [page]");
	lua_setfield(L, -2, "params");
	lua_pushliteral(L,
			"Inspect a paged village goal tree, verified receipts and current blockers");
	lua_setfield(L, -2, "description");
	lua_createtable(L, 0, 1);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_village_goal_command_callback, 1);
	lua_setfield(L, -2, "func");
	lua_call(L, 2, 0);
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_goal_command_callback(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TSTRING);
	const char *param = lua_tostring(L, 2);
	std::istringstream stream(param ? param : "");
	std::vector<std::string> args;
	std::string part;
	while (stream >> part)
		args.push_back(part);
	if (args.empty() || args.size() > 3) {
		pushCommandResult(L, false,
				"Usage: /village_goal <village> [sector-id|goal-key|-|<page>] [page]");
		return 2;
	}

	pushVillageFields(L, args[0]);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		pushCommandResult(L, false, "Unknown village");
		return 2;
	}
	int village = lua_gettop(L);
	const std::string village_id = fieldString(L, village, "id");
	ensureSectorGoals(L, village_id);
	pushVillageFields(L, village_id);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 2);
		pushCommandResult(L, false, "Village storage unavailable");
		return 2;
	}
	lua_remove(L, village);
	village = lua_gettop(L);

	if (args.size() == 1) {
		pushCommandResult(L, true, joinLines(listPage(L, village, 1)));
		return 2;
	}

	const std::string key = args[1];
	double numeric_key = 0;
	const bool is_numeric = parseNumber(key, numeric_key);
	(void)numeric_key;
	if (key == "-" || is_numeric) {
		const int page = is_numeric ? pageNumber(key, 1)
									: (args.size() > 2 ? pageNumber(args[2], 1) : 1);
		pushCommandResult(L, true, joinLines(listPage(L, village, page)));
		return 2;
	}

	const int page = args.size() > 2 ? pageNumber(args[2], 1) : 1;
	std::string stored_key = key;
	lua_getfield(L, village, "goals");
	if (!lua_istable(L, -1)) {
		stored_key.clear();
	} else {
		lua_getfield(L, -1, stored_key.c_str());
		if (lua_isnil(L, -1) || !lua_toboolean(L, -1))
			stored_key.clear();
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	if (stored_key.empty()) {
		lua_getfield(L, lua_upvalueindex(1), "_sector_goal_data");
		lua_getfield(L, -1, "key");
		lua_remove(L, -2);
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		stored_key = valueString(L, -1);
		lua_pop(L, 1);
	}

	const int base = lua_gettop(L);
	lua_getfield(L, lua_upvalueindex(1), "explain_goal");
	lua_pushlstring(L, village_id.data(), village_id.size());
	lua_pushlstring(L, stored_key.data(), stored_key.size());
	lua_call(L, 2, 1);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		pushCommandResult(L, true, "Unknown goal " + key);
		return 2;
	}
	const int goal = lua_gettop(L);
	std::vector<std::string> lines;
	lines.push_back(key + " [" + fieldString(L, goal, "phase") + "] " +
					fieldStringOr(L, goal, "blocker", "no current blocker"));
	lines.push_back("Steps: page " + std::to_string(page));
	lua_getfield(L, goal, "steps");
	const int steps = lua_gettop(L);
	const size_t count = lua_istable(L, steps) ? lua_objlen(L, steps) : 0;
	const uint64_t first = static_cast<uint64_t>(page - 1) * 12;
	for (uint64_t index = first; index < count && index < first + 12; ++index) {
		lua_rawgeti(L, steps, static_cast<lua_Integer>(index + 1));
		const int step = lua_gettop(L);
		const std::string step_key = fieldString(L, step, "key");
		lines.push_back(step_key + ": " + stepBlocker(L, step) + dependencies(L, step));
		lua_pop(L, 1);
	}
	if (first + 12 < count)
		lines.push_back(
				"Use /village_goal <village> " + key + " " + std::to_string(page + 1));
	lua_settop(L, base);
	pushCommandResult(L, true, joinLines(lines));
	return 2;
}
