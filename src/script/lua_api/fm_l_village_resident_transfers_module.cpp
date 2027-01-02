// SPDX-License-Identifier: LGPL-2.1-or-later
// Freeminer

#include "lua_api/fm_l_village_lua_common.h"

#include <string>

namespace
{
using namespace FmVillageLua;

bool callCoreFunction(
		lua_State *L, const char *name, std::initializer_list<int> arguments)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	lua_call(L, static_cast<int>(arguments.size()), 0);
	return true;
}

std::string callCoreString(
		lua_State *L, const char *name, std::initializer_list<int> arguments)
{
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return std::string();
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return std::string();
	}
	for (int argument : arguments)
		lua_pushvalue(L, argument);
	lua_call(L, static_cast<int>(arguments.size()), 1);
	const std::string result = luaValueString(L, -1);
	lua_pop(L, 1);
	return result;
}

void callDofile(lua_State *L, const std::string &path, int results)
{
	lua_getglobal(L, "dofile");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushlstring(L, path.data(), path.size());
	lua_call(L, 1, results);
}

} // namespace

int ModApiFmMob::l_native_village_register_resident_transfers_module_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int deps = 1;
	lua_getfield(L, deps, "api");
	const int api = absoluteIndex(L, -1);
	if (lua_toboolean(L, api) && lua_istable(L, api)) {
		callCoreFunction(L, "native_village_register_resident_transfer_queues", {api});
		callCoreFunction(L, "native_village_register_resident_transfer_handlers", {api});
	}
	lua_pushliteral(L, "freeminer_villagers");
	const int module_name = absoluteIndex(L, -1);
	const std::string modpath = callCoreString(L, "get_modpath", {module_name});
	lua_pop(L, 1);
	if (modpath.empty())
		return 0;
	callDofile(L, modpath + "/fm_commands.lua", 0);
	lua_createtable(L, 0, 7);
	const int helpers = absoluteIndex(L, -1);
	const char *fields[7] = {
			"load", "save", "copy", "expire", "position", "same_position", "MAX_JOBS"};
	for (const char *field : fields) {
		lua_getfield(L, deps, field);
		lua_setfield(L, helpers, field);
	}
	const std::string wheat_path = modpath + "/fm_wheat_planting.lua";
	callDofile(L, wheat_path, 1);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, api);
		lua_pushvalue(L, helpers);
		lua_call(L, 2, 0);
	} else {
		lua_pop(L, 1);
	}
	return 0;
}
