// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <cctype>
#include <string>
#include <unordered_map>

namespace
{
using namespace FmVillageLua;

std::unordered_map<lua_State *, bool> g_active_native_placement;

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool isKnownPlacementCallback(const std::string &name)
{
	static const char *names[] = {"farming:seed_wheat", "default:sapling",
			"default:junglesapling", "default:pine_sapling", "default:acacia_sapling",
			"default:aspen_sapling"};
	for (const char *candidate : names) {
		if (name == candidate)
			return true;
	}
	return false;
}

bool nativeWorker(lua_State *L, int api, int object)
{
	object = absoluteIndex(L, object);
	lua_getfield(L, api, "_active_workers");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	const int workers = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, workers); index <= count; ++index) {
		lua_rawgeti(L, workers, static_cast<lua_Integer>(index));
		const int worker = absoluteIndex(L, -1);
		bool matches = false;
		if (lua_istable(L, worker)) {
			lua_getfield(L, worker, "object");
			matches = luaValuesEqual(L, -1, object);
			lua_pop(L, 1);
		}
		if (matches) {
			lua_pushvalue(L, worker);
			return true;
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return false;
}

int logNativePlacement(lua_State *L)
{
	const int village = lua_upvalueindex(1);
	const int resident = lua_upvalueindex(2);
	const int name = lua_upvalueindex(3);
	const std::string message =
			"[fm_villagers] native node placement village=" + luaValueString(L, village) +
			" resident=" + luaValueString(L, resident) +
			" item=" + luaValueString(L, name);
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	callCoreResults(L, "log", {-2, -1}, 0);
	lua_pop(L, 2);
	return 0;
}

bool defaultLoggingAvailable(lua_State *L)
{
	lua_getglobal(L, "default");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "log_player_action");
	const bool available = lua_isfunction(L, -1) != 0;
	lua_pop(L, 2);
	return available;
}

bool pushItemStackName(lua_State *L, int stack)
{
	if (!lua_toboolean(L, stack)) {
		lua_pushnil(L);
		return false;
	}
	if (!callMethod(L, stack, "get_name", {}, 1))
		lua_pushnil(L);
	return lua_toboolean(L, -1) != 0;
}

bool pushRegisteredItem(lua_State *L, int name)
{
	if (!lua_toboolean(L, name)) {
		lua_pushnil(L);
		return false;
	}
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_items");
	const int items = absoluteIndex(L, -1);
	lua_pushvalue(L, name);
	lua_gettable(L, items);
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	return true;
}

bool pushFarmingPlaceSeed(lua_State *L)
{
	lua_pushliteral(L, "farming");
	lua_rawget(L, LUA_GLOBALSINDEX);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return false;
	}
	lua_getfield(L, -1, "place_seed");
	if (lua_isfunction(L, -1))
		return true;
	lua_pop(L, 2);
	lua_pushnil(L);
	return false;
}

int callWithArgs(lua_State *L, int function, std::initializer_list<int> arguments)
{
	lua_pushvalue(L, function);
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	const int call_top = lua_gettop(L);
	const int arg_count = static_cast<int>(arguments.size());
	lua_call(L, arg_count, LUA_MULTRET);
	return lua_gettop(L) - call_top + 1 + arg_count;
}

int withNativeLogging(lua_State *L, int worker, const std::string &name, int callback,
		std::initializer_list<int> arguments)
{
	bool &active = g_active_native_placement[L];
	if (active || !defaultLoggingAvailable(L))
		return callWithArgs(L, callback, arguments);
	active = true;
	lua_getglobal(L, "default");
	const int default_table = absoluteIndex(L, -1);
	lua_getfield(L, default_table, "log_player_action");
	const int previous_log = absoluteIndex(L, -1);
	lua_getfield(L, worker, "village");
	lua_getfield(L, worker, "resident");
	lua_pushlstring(L, name.data(), name.size());
	lua_pushcclosure(L, logNativePlacement, 3);
	lua_setfield(L, default_table, "log_player_action");

	lua_pushvalue(L, callback);
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	const int call_top = lua_gettop(L);
	const int arg_count = static_cast<int>(arguments.size());
	const bool ok = lua_pcall(L, arg_count, LUA_MULTRET, 0) == 0;
	const int result_count = lua_gettop(L) - call_top + 1 + arg_count;
	// Restore previous log callback without disturbing results/error.
	lua_pushvalue(L, default_table);
	lua_pushvalue(L, previous_log);
	lua_setfield(L, -2, "log_player_action");
	lua_pop(L, 1);
	active = false;
	if (!ok)
		lua_error(L);
	return result_count;
}

int placeVillageNode(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int original_place = lua_upvalueindex(2);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	const int stack = 1;
	const int object = 2;
	const int pointed = 3;
	const int param2 = 4;
	const int actor_name = 5;
	pushItemStackName(L, stack);
	const int name = absoluteIndex(L, -1);
	const bool have_name = lua_toboolean(L, name) != 0;
	const std::string name_text = have_name ? luaValueString(L, name) : std::string();
	pushRegisteredItem(L, name);
	const int definition = absoluteIndex(L, -1);
	int worker = 0;
	if (lua_toboolean(L, definition) && have_name &&
			isKnownPlacementCallback(name_text)) {
		nativeWorker(L, api, object);
		worker = absoluteIndex(L, -1);
	} else {
		lua_pushnil(L);
		worker = absoluteIndex(L, -1);
	}
	bool use_callback =
			lua_toboolean(L, worker) != 0 && lua_toboolean(L, definition) != 0;
	int on_place = 0;
	if (use_callback) {
		lua_getfield(L, definition, "on_place");
		on_place = absoluteIndex(L, -1);
		use_callback = lua_isfunction(L, on_place) != 0;
	}
	if (!use_callback) {
		lua_pushvalue(L, original_place);
		lua_pushvalue(L, stack);
		lua_pushvalue(L, object);
		lua_pushvalue(L, pointed);
		lua_pushvalue(L, param2);
		lua_pushvalue(L, actor_name);
		const int call_top = lua_gettop(L);
		lua_call(L, 5, LUA_MULTRET);
		return lua_gettop(L) - call_top + 6;
	}
	return withNativeLogging(
			L, worker, name_text, on_place, {stack, object, pointed, param2});
}

int placeDefaultWheatSeed(lua_State *L)
{
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int stack = 1;
	const int object = 2;
	const int pointed = 3;
	pushFarmingPlaceSeed(L);
	const int callback = absoluteIndex(L, -1);
	if (!lua_isfunction(L, callback)) {
		lua_pushnil(L);
		return 1;
	}
	const int api = lua_upvalueindex(1);
	nativeWorker(L, api, object);
	const int worker = absoluteIndex(L, -1);
	lua_pushliteral(L, "farming:wheat_1");
	const int plant = absoluteIndex(L, -1);
	if (!lua_toboolean(L, worker))
		return callWithArgs(L, callback, {stack, object, pointed, plant});
	return withNativeLogging(
			L, worker, "farming:seed_wheat", callback, {stack, object, pointed, plant});
}

bool parseFarmingSeedName(
		const std::string &name, std::string *modname, std::string *plantname)
{
	const std::string separator = ":seed_";
	const std::size_t pos = name.find(separator);
	if (pos == std::string::npos || pos == 0)
		return false;
	const std::string prefix = name.substr(0, pos);
	const std::string suffix = name.substr(pos + separator.size());
	if (suffix.empty())
		return false;
	auto valid = [](const std::string &value) {
		for (unsigned char c : value) {
			if (!std::isalnum(c) && c != '_' && c != '-')
				return false;
		}
		return true;
	};
	if (!valid(prefix) || !valid(suffix))
		return false;
	*modname = prefix;
	*plantname = suffix;
	return true;
}

int placeRegisteredFarmingSeed(lua_State *L)
{
	if (lua_gettop(L) < 3)
		lua_settop(L, 3);
	const int stack = 1;
	const int object = 2;
	const int pointed = 3;
	pushItemStackName(L, stack);
	const int name = absoluteIndex(L, -1);
	const bool have_name = lua_toboolean(L, name) != 0;
	const std::string name_text = have_name ? luaValueString(L, name) : std::string();
	std::string modname, plantname;
	const bool parsed =
			have_name && parseFarmingSeedName(name_text, &modname, &plantname);
	pushFarmingPlaceSeed(L);
	const int callback = absoluteIndex(L, -1);
	bool valid = parsed && lua_isfunction(L, callback);
	if (valid) {
		lua_pushliteral(L, "farming");
		lua_rawget(L, LUA_GLOBALSINDEX);
		const int farming_mod = absoluteIndex(L, -1);
		valid = lua_istable(L, farming_mod) != 0;
		if (valid) {
			lua_getfield(L, farming_mod, "registered_plants");
			valid = lua_istable(L, -1) != 0;
			if (valid) {
				lua_pushlstring(L, plantname.data(), plantname.size());
				lua_gettable(L, -2);
				valid = lua_toboolean(L, -1) != 0;
			}
		}
	}
	if (valid)
		valid = pushRegisteredItem(L, name);
	if (!valid) {
		lua_pushnil(L);
		return 1;
	}
	const int api = lua_upvalueindex(1);
	nativeWorker(L, api, object);
	const int worker = absoluteIndex(L, -1);
	const std::string plant = modname + ":" + plantname + "_1";
	lua_pushlstring(L, plant.data(), plant.size());
	const int plant_index = absoluteIndex(L, -1);
	if (!lua_toboolean(L, worker))
		return callWithArgs(L, callback, {stack, object, pointed, plant_index});
	return withNativeLogging(
			L, worker, name_text, callback, {stack, object, pointed, plant_index});
}

int getPlayerNameForActor(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	return 1;
}

int useDefaultWheatHoe(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 4)
		lua_settop(L, 4);
	const int stack = 1;
	const int object = 2;
	const int pointed = 3;
	const int actor = 4;
	nativeWorker(L, api, object);
	const int worker = absoluteIndex(L, -1);
	pushItemStackName(L, stack);
	const int name = absoluteIndex(L, -1);
	const bool have_name = lua_toboolean(L, name) != 0;
	const std::string name_text = have_name ? luaValueString(L, name) : std::string();
	pushRegisteredItem(L, name);
	const int definition = absoluteIndex(L, -1);
	bool ok = lua_toboolean(L, worker) != 0 && have_name &&
			  lua_toboolean(L, definition) != 0;
	if (ok) {
		lua_getfield(L, worker, "travel");
		const int travel = absoluteIndex(L, -1);
		ok = lua_toboolean(L, travel) != 0 && lua_istable(L, travel);
		if (ok) {
			lua_getfield(L, travel, "job");
			const int job = absoluteIndex(L, -1);
			ok = lua_toboolean(L, job) != 0 && lua_istable(L, job);
			if (ok) {
				lua_getfield(L, job, "actor");
				ok = luaValuesEqual(L, -1, actor);
			}
		}
	}
	if (ok) {
		lua_pushlstring(L, name_text.data(), name_text.size());
		const int group_name = absoluteIndex(L, -1);
		lua_pushliteral(L, "hoe");
		const int group = absoluteIndex(L, -1);
		callCoreResults(L, "get_item_group", {group_name, group}, 1);
		ok = lua_isnumber(L, -1) && lua_tonumber(L, -1) > 0;
	}
	if (ok) {
		lua_getfield(L, definition, "on_use");
		ok = lua_isfunction(L, -1) != 0;
	}
	if (!ok) {
		lua_pushnil(L);
		return 1;
	}
	const int on_use = absoluteIndex(L, -1);
	lua_createtable(L, 0, 1);
	const int user = absoluteIndex(L, -1);
	lua_pushvalue(L, actor);
	lua_pushcclosure(L, getPlayerNameForActor, 1);
	lua_setfield(L, user, "get_player_name");
	return callWithArgs(L, on_use, {stack, user, pointed});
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

int ModApiFmMob::l_native_village_register_default_placement_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_getfield(L, api, "place_village_node");
	const int original_place = absoluteIndex(L, -1);
	setClosureField(
			L, api, "place_village_node", placeVillageNode, {api, original_place});
	setClosureField(L, api, "place_default_wheat_seed", placeDefaultWheatSeed, {api});
	setClosureField(
			L, api, "place_registered_farming_seed", placeRegisteredFarmingSeed, {api});
	setClosureField(L, api, "use_default_wheat_hoe", useDefaultWheatHoe, {api});
	return 0;
}
