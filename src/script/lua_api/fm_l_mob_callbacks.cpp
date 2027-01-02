// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_mob_lua_stat_definition.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/c_content.h"
#include "common/c_converter.h"
#include "cpp_api/s_internal.h"
#include "contrib/itemsao.h"
#include "gamedef.h"
#include "inventory.h"
#include "itemdef.h"
#include "itemgroup.h"
#include "log.h"
#include "lua_api/l_object.h"
#include "mapblock.h"
#include "nodedef.h"
#include "player.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_level.h"
#include "server/fm_mob_population.h"
#include "server/fm_mob_path.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "server/serveractiveobject.h"
#include "server.h"
#include "settings.h"
#include "staticobject.h"
#include "tool.h"

void ScriptApiFmMob::fm_mob_Ate(u16 mob_id, const std::string &food_name)
{
	SCRIPTAPI_PRECHECKHEADER
	const int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, mob_id);
	if (!lua_istable(L, -1))
		return;
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "on_eat");
	if (lua_isnil(L, -1))
		return;
	if (!lua_isfunction(L, -1))
		throw LuaError("Native mob on_eat must be a function");
	lua_pushvalue(L, instance);
	lua_pushlstring(L, food_name.data(), food_name.size());
	setOriginFromTable(instance);
	PCALL_RES(lua_pcall(L, 2, 0, error_handler));
}

void ScriptApiFmMob::fm_mob_HuntWarning(u16 mob_id, ServerActiveObject *prey)
{
	SCRIPTAPI_PRECHECKHEADER

	int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, mob_id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "on_hunt_warning");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 3);
		return;
	}
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pushvalue(L, instance);
	if (prey)
		objectrefGetOrCreate(L, prey);
	else
		lua_pushnil(L);
	setOriginFromTable(instance);
	PCALL_RES(lua_pcall(L, 2, 0, error_handler));
	lua_pop(L, 2); // instance, error handler
}

void ScriptApiFmMob::fm_mob_Alarm(u16 mob_id)
{
	SCRIPTAPI_PRECHECKHEADER

	const int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, mob_id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "on_alarm");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 3);
		return;
	}
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pushvalue(L, instance);
	setOriginFromTable(instance);
	PCALL_RES(lua_pcall(L, 1, 0, error_handler));
	lua_pop(L, 2); // instance, error handler
}

void ScriptApiFmMob::fm_mob_Activate(u16 id, const std::string &staticdata, u32 dtime_s)
{
	SCRIPTAPI_PRECHECKHEADER

	int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "on_activate");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 3);
		return;
	}
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pushvalue(L, instance);
	lua_pushlstring(L, staticdata.data(), staticdata.size());
	lua_pushinteger(L, dtime_s);
	setOriginFromTable(instance);
	PCALL_RES(lua_pcall(L, 3, 0, error_handler));
	lua_pop(L, 2); // instance, error handler
}

bool ScriptApiFmMob::fm_mob_DeserializeLegacyNpcState(
		const std::string &staticdata, FmMobLegacyNpcState *state)
{
	SCRIPTAPI_PRECHECKHEADER
	if (!state || staticdata.empty() ||
			staticdata.size() > fm_mob_sao_detail::FM_MOB_MAX_LUA_STATE)
		return false;
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushlstring(L, staticdata.data(), staticdata.size());
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	const int saved = lua_gettop(L);
	auto read_string = [&](const char *field, std::size_t limit) {
		std::string value;
		lua_getfield(L, saved, field);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			if (length <= limit)
				value.assign(text, length);
		}
		lua_pop(L, 1);
		return value;
	};
	FmMobLegacyNpcState imported;
	imported.display_name = read_string("display_name", 64);
	imported.earth_home_key = read_string("earth_home_key", 192);
	lua_getfield(L, saved, "earth_citizen");
	imported.earth_citizen = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, saved, "familiar");
	if (lua_istable(L, -1)) {
		const int familiar = lua_gettop(L);
		const std::size_t count = lua_objlen(L, familiar);
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, familiar, static_cast<int>(i));
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				break;
			}
			if (lua_type(L, -1) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *text = lua_tolstring(L, -1, &length);
				if (length > 0 && length <= 64 && imported.familiar.size() < 16)
					imported.familiar.emplace_back(text, length);
			}
			lua_pop(L, 1);
			if (imported.familiar.size() >= 16)
				break;
		}
	}
	lua_settop(L, base);
	*state = std::move(imported);
	return true;
}

std::string ScriptApiFmMob::fm_mob_GetStringField(u16 id, const char *field)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(std::string())
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	lua_getfield(L, -1, field);
	std::string value;
	if (lua_type(L, -1) == LUA_TSTRING)
		value = lua_tostring(L, -1);
	lua_pop(L, 2);
	return value;
}

void ScriptApiFmMob::fm_mob_SetStringField(
		u16 id, const char *field, const std::string &value)
{
	SCRIPTAPI_PRECHECKHEADER
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushlstring(L, value.data(), value.size());
	lua_setfield(L, -2, field);
	lua_pop(L, 1);
}

bool ScriptApiFmMob::fm_mob_GetBoolField(u16 id, const char *field)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, field);
	const bool value = lua_isboolean(L, -1) && lua_toboolean(L, -1);
	lua_pop(L, 2);
	return value;
}

void ScriptApiFmMob::fm_mob_SetBoolField(u16 id, const char *field, bool value)
{
	SCRIPTAPI_PRECHECKHEADER
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushboolean(L, value);
	lua_setfield(L, -2, field);
	lua_pop(L, 1);
}

std::vector<std::string> ScriptApiFmMob::fm_mob_GetStringArrayField(
		u16 id, const char *field, std::size_t limit, std::size_t item_limit)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(std::vector<std::string>())
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	lua_getfield(L, -1, field);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return {};
	}
	const int table = lua_gettop(L);
	const std::size_t count = std::min<std::size_t>(lua_objlen(L, table), limit);
	std::vector<std::string> values;
	values.reserve(count);
	for (std::size_t i = 1; i <= count && values.size() < limit; ++i) {
		lua_rawgeti(L, table, static_cast<int>(i));
		if (lua_type(L, -1) == LUA_TSTRING) {
			const std::size_t length = lua_objlen(L, -1);
			if (length > 0 && length <= item_limit)
				values.emplace_back(lua_tostring(L, -1), length);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 2);
	return values;
}

void ScriptApiFmMob::fm_mob_Deactivate(u16 id, bool removal)
{
	SCRIPTAPI_PRECHECKHEADER

	int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "on_deactivate");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 3);
		return;
	}
	luaL_checktype(L, -1, LUA_TFUNCTION);
	lua_pushvalue(L, instance);
	lua_pushboolean(L, removal);
	setOriginFromTable(instance);
	PCALL_RES(lua_pcall(L, 2, 0, error_handler));
	lua_pop(L, 2); // instance, error handler
}

void ScriptApiFmMob::fm_mob_Remove(u16 id)
{
	SCRIPTAPI_PRECHECKHEADER
	const auto instance = m_native_instance_refs.find(id);
	if (instance != m_native_instance_refs.end()) {
		luaL_unref(L, LUA_REGISTRYINDEX, instance->second);
		m_native_instance_refs.erase(instance);
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mobs");
	lua_pushinteger(L, id);
	lua_pushnil(L);
	lua_settable(L, -3);
	lua_pop(L, 2);
}

namespace
{
void pushNativeMobEventData(lua_State *L, ServerActiveObject *object)
{
	const auto *mob = dynamic_cast<FmMobSAO *>(object);
	lua_newtable(L);
	if (!mob)
		return;
	auto set_string = [L](const char *name, const std::string &value) {
		if (value.empty())
			return;
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, -2, name);
	};
	set_string("display_name", mob->getNpcDisplayName());
	set_string("earth_home_key", mob->getEarthHomeKey());
	set_string("village_id", mob->getVillageId());
	set_string("resident_id", mob->getResidentId());
	lua_pushboolean(L, mob->isEarthCitizen());
	lua_setfield(L, -2, "earth_citizen");
}
} // namespace

bool ScriptApiFmMob::fm_mob_Punch(u16 id, ServerActiveObject *mob,
		ServerActiveObject *puncher, float time_from_last_punch,
		const ToolCapabilities &toolcap, v3f dir, s32 damage, bool has_callback)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)

	int error_handler = PUSH_ERROR_HANDLER(L);
	bool handled = false;
	if (has_callback) {
		fm_mob_GetInstance(L, id);
		if (lua_istable(L, -1)) {
			const int instance = lua_gettop(L);
			lua_getfield(L, instance, "on_punch");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, instance);
				if (puncher)
					objectrefGetOrCreate(L, puncher);
				else
					lua_pushnil(L);
				lua_pushnumber(L, time_from_last_punch);
				push_tool_capabilities(L, toolcap);
				push_v3f(L, dir);
				lua_pushinteger(L, damage);
				setOriginFromTable(instance);
				PCALL_RES(lua_pcall(L, 6, 1, error_handler));
				handled = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_punch");
	if (lua_istable(L, -1)) {
		const int callbacks = lua_gettop(L);
		const std::size_t count = lua_objlen(L, callbacks);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, callbacks, static_cast<int>(index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "mod_origin");
			const std::string origin = lua_type(L, -1) == LUA_TSTRING
											   ? lua_tostring(L, -1)
											   : "native mob punch observer";
			lua_pop(L, 1);
			setOriginDirect(origin.c_str());
			lua_getfield(L, entry, "callback");
			if (lua_isfunction(L, -1)) {
				if (mob)
					objectrefGetOrCreate(L, mob);
				else
					lua_pushnil(L);
				if (puncher)
					objectrefGetOrCreate(L, puncher);
				else
					lua_pushnil(L);
				lua_pushnumber(L, time_from_last_punch);
				push_tool_capabilities(L, toolcap);
				push_v3f(L, dir);
				lua_pushinteger(L, damage);
				auto *native_mob = dynamic_cast<FmMobSAO *>(mob);
				const std::string species =
						native_mob ? native_mob->getName() : std::string();
				lua_pushlstring(L, species.data(), species.size());
				pushNativeMobEventData(L, mob);
				PCALL_RES(lua_pcall(L, 8, 1, error_handler));
				handled = handled ||
						  (lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1));
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 2); // registry, core
	lua_pop(L, 1); // error handler
	return handled;
}

bool ScriptApiFmMob::fm_mob_Rightclick(u16 id, ServerActiveObject *mob,
		ServerActiveObject *clicker, const std::string &species,
		const std::string &display_name, bool earth_citizen,
		const std::string &earth_home_key, bool has_callback)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)

	int error_handler = PUSH_ERROR_HANDLER(L);
	bool handled = false;
	if (has_callback) {
		fm_mob_GetInstance(L, id);
		if (lua_istable(L, -1)) {
			const int instance = lua_gettop(L);
			lua_getfield(L, instance, "on_rightclick");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, instance);
				if (clicker)
					objectrefGetOrCreate(L, clicker);
				else
					lua_pushnil(L);
				setOriginFromTable(instance);
				PCALL_RES(lua_pcall(L, 2, 1, error_handler));
				handled = lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1);
				lua_pop(L, 1); // result
			} else {
				lua_pop(L, 1); // callback
			}
			lua_pop(L, 1); // instance
		} else {
			lua_pop(L, 1); // missing instance
		}
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_rightclick");
	if (lua_istable(L, -1)) {
		const int callbacks = lua_gettop(L);
		const std::size_t count = lua_objlen(L, callbacks);
		for (std::size_t index = 1; index <= count; ++index) {
			lua_rawgeti(L, callbacks, static_cast<int>(index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "mod_origin");
			const std::string origin = lua_type(L, -1) == LUA_TSTRING
											   ? lua_tostring(L, -1)
											   : "native mob rightclick observer";
			lua_pop(L, 1);
			setOriginDirect(origin.c_str());
			lua_getfield(L, entry, "callback");
			if (lua_isfunction(L, -1)) {
				if (mob)
					objectrefGetOrCreate(L, mob);
				else
					lua_pushnil(L);
				if (clicker)
					objectrefGetOrCreate(L, clicker);
				else
					lua_pushnil(L);
				lua_pushlstring(L, species.data(), species.size());
				pushNativeMobEventData(L, mob);
				lua_pushlstring(L, display_name.data(), display_name.size());
				lua_setfield(L, -2, "display_name");
				lua_pushboolean(L, earth_citizen);
				lua_setfield(L, -2, "earth_citizen");
				lua_pushlstring(L, earth_home_key.data(), earth_home_key.size());
				lua_setfield(L, -2, "earth_home_key");
				PCALL_RES(lua_pcall(L, 4, 1, error_handler));
				handled = handled ||
						  (lua_type(L, -1) == LUA_TBOOLEAN && lua_toboolean(L, -1));
				lua_pop(L, 1); // result
			} else {
				lua_pop(L, 1); // callback
			}
			lua_pop(L, 1); // callback entry
		}
	}
	lua_pop(L, 2); // registry, core
	lua_pop(L, 1); // error handler
	return handled;
}

void ScriptApiFmMob::fm_mob_Death(
		u16 id, ServerActiveObject *mob, ServerActiveObject *killer, bool has_callback)
{
	SCRIPTAPI_PRECHECKHEADER

	int error_handler = PUSH_ERROR_HANDLER(L);
	if (has_callback) {
		fm_mob_GetInstance(L, id);
		if (lua_istable(L, -1)) {
			const int instance = lua_gettop(L);
			lua_getfield(L, instance, "on_death");
			if (lua_isfunction(L, -1)) {
				lua_pushvalue(L, instance);
				if (killer)
					objectrefGetOrCreate(L, killer);
				else
					lua_pushnil(L);
				setOriginFromTable(instance);
				PCALL_RES(lua_pcall(L, 2, 0, error_handler));
			} else {
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
	}

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_death");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 3); // callback registry, core, error handler
		return;
	}
	const int callbacks = lua_gettop(L);
	const std::size_t callback_count = lua_objlen(L, callbacks);
	for (std::size_t index = 1; index <= callback_count; ++index) {
		lua_rawgeti(L, callbacks, static_cast<int>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int callback_entry = lua_gettop(L);
		lua_getfield(L, callback_entry, "mod_origin");
		const std::string origin = lua_type(L, -1) == LUA_TSTRING
										   ? lua_tostring(L, -1)
										   : "native mob death observer";
		lua_pop(L, 1);
		setOriginDirect(origin.c_str());
		lua_getfield(L, callback_entry, "callback");
		if (lua_isfunction(L, -1)) {
			if (mob)
				objectrefGetOrCreate(L, mob);
			else
				lua_pushnil(L);
			if (killer)
				objectrefGetOrCreate(L, killer);
			else
				lua_pushnil(L);
			auto *native_mob = dynamic_cast<FmMobSAO *>(mob);
			const std::string species =
					native_mob ? native_mob->getName() : std::string();
			lua_pushlstring(L, species.data(), species.size());
			pushNativeMobEventData(L, mob);
			PCALL_RES(lua_pcall(L, 4, 0, error_handler));
		} else {
			lua_pop(L, 1);
		}
		lua_pop(L, 1); // callback entry
	}
	lua_pop(L, 3); // callback registry, core, error handler
}

void ScriptApiFmMob::fm_mob_NotifyDeactivate(ServerActiveObject *mob, bool removal)
{
	SCRIPTAPI_PRECHECKHEADER
	const int error_handler = PUSH_ERROR_HANDLER(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_deactivate");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 3);
		return;
	}
	const int callbacks = lua_gettop(L);
	const std::size_t callback_count = lua_objlen(L, callbacks);
	for (std::size_t index = 1; index <= callback_count; ++index) {
		lua_rawgeti(L, callbacks, static_cast<int>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int callback_entry = lua_gettop(L);
		lua_getfield(L, callback_entry, "mod_origin");
		const std::string origin = lua_type(L, -1) == LUA_TSTRING
										   ? lua_tostring(L, -1)
										   : "native mob deactivation observer";
		lua_pop(L, 1);
		setOriginDirect(origin.c_str());
		lua_getfield(L, callback_entry, "callback");
		if (lua_isfunction(L, -1)) {
			if (mob)
				objectrefGetOrCreate(L, mob);
			else
				lua_pushnil(L);
			auto *lua_mob = dynamic_cast<LuaEntitySAO *>(mob);
			const std::string name = lua_mob ? lua_mob->getName() : std::string();
			lua_pushlstring(L, name.data(), name.size());
			const std::string guid = mob ? mob->getGUID() : std::string();
			lua_pushlstring(L, guid.data(), guid.size());
			lua_pushboolean(L, removal);
			pushNativeMobEventData(L, mob);
			PCALL_RES(lua_pcall(L, 5, 0, error_handler));
		} else {
			lua_pop(L, 1);
		}
		lua_pop(L, 1); // callback entry
	}
	lua_pop(L, 3); // callback registry, core, error handler
}
