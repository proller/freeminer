#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "content/mods.h"
#include "gamedef.h"
#include "server.h"
#include "server/fm_value.h"
#include "server/fm_village_store.h"

namespace
{
constexpr const char *FM_VILLAGE_MOD_NAME = "freeminer_villagers";
constexpr int FM_VALUE_MAX_DEPTH = 64;
constexpr std::size_t FM_VALUE_MAX_NODES = 200000;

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

bool valueFromLua(
		lua_State *L, int index, fm_value::Value &out, int depth, std::size_t &nodes)
{
	if (depth > FM_VALUE_MAX_DEPTH || ++nodes > FM_VALUE_MAX_NODES)
		return false;
	switch (lua_type(L, index)) {
	case LUA_TNIL:
		out = fm_value::Value::null();
		return true;
	case LUA_TBOOLEAN:
		out = fm_value::Value::boolean(lua_toboolean(L, index));
		return true;
	case LUA_TNUMBER: {
		const lua_Number number = lua_tonumber(L, index);
		if (!std::isfinite(number))
			return false;
		if (std::floor(number) == number &&
				number >= static_cast<lua_Number>(
								  std::numeric_limits<std::int64_t>::min()) &&
				number <=
						static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max()))
			out = fm_value::Value::integer(static_cast<std::int64_t>(number));
		else
			out = fm_value::Value::real(number);
		return true;
	}
	case LUA_TSTRING: {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, index, &length);
		out = fm_value::Value::text(std::string(text, length));
		return true;
	}
	case LUA_TTABLE: {
		std::vector<fm_value::Value> entries;
		lua_pushnil(L);
		while (lua_next(L, index) != 0) {
			const int value = lua_gettop(L);
			fm_value::Value key, stored;
			if (!valueFromLua(L, value - 1, key, depth + 1, nodes) || !key.isKey() ||
					!valueFromLua(L, value, stored, depth + 1, nodes))
				return false;
			entries.push_back(
					fm_value::Value::array({std::move(key), std::move(stored)}));
			lua_pop(L, 1);
		}
		out = fm_value::Value::object(std::move(entries));
		return true;
	}
	default:
		return false;
	}
}

bool valueToLua(lua_State *L, const fm_value::Value &value, int depth)
{
	if (depth > FM_VALUE_MAX_DEPTH || !lua_checkstack(L, 4))
		return false;
	switch (value.type()) {
	case fm_value::Value::Type::Null:
		lua_pushnil(L);
		return true;
	case fm_value::Value::Type::Bool:
		lua_pushboolean(L, value.asBool());
		return true;
	case fm_value::Value::Type::Int:
		lua_pushinteger(L, value.asInt());
		return true;
	case fm_value::Value::Type::Double:
		lua_pushnumber(L, value.asDouble());
		return true;
	case fm_value::Value::Type::String:
		lua_pushlstring(L, value.asString().data(), value.asString().size());
		return true;
	case fm_value::Value::Type::Array:
		lua_newtable(L);
		for (std::size_t i = 0; i < value.children().size(); ++i) {
			if (!valueToLua(L, value.children()[i], depth + 1))
				return false;
			lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
		}
		return true;
	case fm_value::Value::Type::Object:
		lua_newtable(L);
		for (const fm_value::Value &entry : value.children()) {
			if (!entry.isArray() || entry.children().size() != 2)
				return false;
			if (!valueToLua(L, entry.children()[0], depth + 1) ||
					!valueToLua(L, entry.children()[1], depth + 1))
				return false;
			lua_settable(L, -3);
		}
		return true;
	}
	return false;
}

ModStorageDatabase *storageDatabase(lua_State *L)
{
	if (Server *server = ModApiBase::getServer(L))
		return server->getModStorageDatabase();
	IGameDef *gamedef = ModApiBase::getGameDef(L);
	return gamedef ? gamedef->getModStorageDatabase() : nullptr;
}

} // namespace
