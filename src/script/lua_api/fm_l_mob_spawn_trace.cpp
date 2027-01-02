// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "log.h"

namespace
{
constexpr const char *FM_MOB_SPAWN_TRACE_METATABLE = "freeminer.native_mob_spawn_trace";

struct FmMobSpawnTraceContext
{
	bool requested = false;
	bool available = false;
};

FmMobSpawnTraceContext *testContext(lua_State *L, int index)
{
	return static_cast<FmMobSpawnTraceContext *>(
			luaL_testudata(L, index, FM_MOB_SPAWN_TRACE_METATABLE));
}

bool pushCoreFunction(lua_State *L, const char *name)
{
	if (!lua_checkstack(L, 4))
		return false;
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
	return true;
}

bool coreFunctionAvailable(lua_State *L, const char *name)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, name);
	const bool available = lua_isfunction(L, -1);
	lua_settop(L, base);
	return available;
}

bool readTraceRequested(lua_State *L)
{
	const int base = lua_gettop(L);
	bool requested = false;
	lua_getglobal(L, "core");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "settings");
		if (!lua_isnil(L, -1)) {
			const int settings = lua_gettop(L);
			lua_getfield(L, settings, "get");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, settings);
				lua_pushliteral(L, "debug_log_level");
				if (lua_pcall(L, 2, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING)
					requested = std::string(lua_tostring(L, -1)) == "trace";
			}
		}
	}
	lua_settop(L, base);
	return requested;
}

std::string normalizeText(const char *text, std::size_t length)
{
	std::string value(text, length);
	if (value.size() > 160)
		value.resize(160);
	for (char &character : value) {
		const unsigned char byte = static_cast<unsigned char>(character);
		const bool safe = (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') ||
						  (byte >= 'a' && byte <= 'z') || character == '_' ||
						  character == ':' || character == '-' || character == '.';
		if (!safe)
			character = '_';
	}
	return value;
}

std::string normalizeValue(lua_State *L, int index)
{
	switch (lua_type(L, index)) {
	case LUA_TSTRING: {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, index, &length);
		return normalizeText(text, length);
	}
	case LUA_TNUMBER: {
		char buffer[64];
		std::snprintf(buffer, sizeof(buffer), "%.14g", lua_tonumber(L, index));
		return normalizeText(buffer, std::strlen(buffer));
	}
	case LUA_TBOOLEAN:
		return lua_toboolean(L, index) ? "true" : "false";
	default:
		return "unknown";
	}
}

std::string formatCoordinate(lua_Number value)
{
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%.3f", value);
	return normalizeText(buffer, std::strlen(buffer));
}

int traceEnabled(lua_State *L)
{
	auto *context = testContext(L, lua_upvalueindex(1));
	lua_pushboolean(L, context && context->requested && context->available);
	return 1;
}

int traceEmit(lua_State *L)
{
	auto *context = testContext(L, lua_upvalueindex(1));
	if (!context || !context->requested || !context->available || !lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	if (lua_type(L, 1) != LUA_TTABLE) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 1, "species");
	lua_getfield(L, 1, "position");
	if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t species_length = 0;
	const char *species_text = lua_tolstring(L, -2, &species_length);
	const int position = lua_gettop(L);
	lua_getfield(L, position, "x");
	lua_getfield(L, position, "y");
	lua_getfield(L, position, "z");
	const lua_Number x = lua_tonumber(L, -3);
	const lua_Number y = lua_tonumber(L, -2);
	const lua_Number z = lua_tonumber(L, -1);
	const bool valid_position = lua_isnumber(L, -3) && lua_isnumber(L, -2) &&
								lua_isnumber(L, -1) && std::isfinite(x) &&
								std::isfinite(y) && std::isfinite(z);
	lua_pop(L, 3);
	if (!valid_position || species_length == 0 || species_length > 256) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string species(species_text, species_length);

	const int query_base = lua_gettop(L);
	bool selected = false;
	if (pushCoreFunction(L, "native_mob_trace_enabled")) {
		lua_pushlstring(L, species.data(), species.size());
		lua_pushvalue(L, position);
		lua_pushliteral(L, "spawn");
		if (lua_pcall(L, 3, 1, 0) == 0)
			selected = lua_toboolean(L, -1);
	}
	lua_settop(L, query_base);
	if (!selected) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}

	std::string message = "[fm_mob] event=spawn_rejected";
	message += " reason=";
	lua_getfield(L, 1, "reason");
	message += normalizeValue(L, -1);
	lua_pop(L, 1);
	message += " species=";
	message += normalizeText(species.data(), species.size());
	message += " pos_nodes=";
	message += formatCoordinate(x);
	message += ",";
	message += formatCoordinate(y);
	message += ",";
	message += formatCoordinate(z);
	const char *fields[] = {"gate", "ground", "light", "heat", "water_heat_adjustment",
			"spawn_temperature", "humidity", "min_light", "max_light", "player_distance",
			"min_player_distance", "max_player_distance", "detail"};
	for (const char *field : fields) {
		lua_getfield(L, 1, field);
		if (!lua_isnil(L, -1)) {
			message += " ";
			message += field;
			message += "=";
			message += normalizeValue(L, -1);
		}
		lua_pop(L, 1);
	}
	tracestream << message << std::endl;
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}
} // namespace

int ModApiFmMob::l_native_mob_spawn_trace(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnTraceContext));
	auto *context = new (storage) FmMobSpawnTraceContext();
	context->requested = readTraceRequested(L);
	context->available = coreFunctionAvailable(L, "native_mob_trace_enabled") &&
						 coreFunctionAvailable(L, "log");
	if (luaL_newmetatable(L, FM_MOB_SPAWN_TRACE_METATABLE)) {
		lua_pushcfunction(L, [](lua_State *state) -> int {
			auto *gc = static_cast<FmMobSpawnTraceContext *>(lua_touserdata(state, 1));
			if (gc)
				gc->~FmMobSpawnTraceContext();
			return 0;
		});
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	const int context_index = lua_gettop(L);
	lua_createtable(L, 0, 2);
	lua_pushvalue(L, context_index);
	lua_pushcclosure(L, traceEnabled, 1);
	lua_setfield(L, -2, "enabled");
	lua_pushvalue(L, context_index);
	lua_pushcclosure(L, traceEmit, 1);
	lua_setfield(L, -2, "emit");
	return 1;
}
