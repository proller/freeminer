// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <unordered_map>

namespace
{
constexpr const char *FM_VILLAGE_RETRY_CONTEXT_METATABLE =
		"freeminer.native_village_retry_context";

struct FmVillageRetryContext
{
	std::unordered_map<std::string, double> deadlines;
};

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

FmVillageRetryContext *testContext(lua_State *L, int index)
{
	auto *context = static_cast<FmVillageRetryContext *>(lua_touserdata(L, index));
	if (!context || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, FM_VILLAGE_RETRY_CONTEXT_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2) != 0;
	lua_pop(L, 2);
	return matches ? context : nullptr;
}

int gcContext(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (context)
		context->~FmVillageRetryContext();
	return 0;
}

bool appendValue(lua_State *L, int index, std::string *result)
{
	if (lua_type(L, index) != LUA_TSTRING && lua_type(L, index) != LUA_TNUMBER)
		return false;
	size_t length = 0;
	const char *value = lua_tolstring(L, index, &length);
	if (!value)
		return false;
	result->append(value, length);
	return true;
}

bool appendField(lua_State *L, int table, const char *field, std::string *result)
{
	lua_getfield(L, table, field);
	const bool valid = appendValue(L, -1, result);
	lua_pop(L, 1);
	return valid;
}

bool appendPosition(
		lua_State *L, int job, const char *field, const char *label, std::string *result)
{
	lua_getfield(L, job, field);
	if (lua_isnil(L, -1) || !lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		return true;
	}
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	const int position = lua_gettop(L);
	result->append(label);
	int axis_index = 0;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, position, axis);
		const bool valid = appendValue(L, -1, result);
		lua_pop(L, 1);
		if (!valid) {
			lua_pop(L, 1);
			return false;
		}
		if (++axis_index < 3)
			result->push_back(':');
	}
	lua_pop(L, 1);
	return true;
}

bool makeJobKey(lua_State *L, int village, int job, int resident, std::string *key)
{
	village = absoluteIndex(L, village);
	job = absoluteIndex(L, job);
	if (resident)
		resident = absoluteIndex(L, resident);
	key->clear();
	if (!appendValue(L, village, key))
		return false;
	key->push_back(':');
	if (!appendField(L, job, "id", key))
		return false;
	key->push_back(':');
	if (!appendField(L, job, "kind", key) ||
			!appendPosition(L, job, "work_pos", ":work:", key) ||
			!appendPosition(L, job, "target", ":target:", key))
		return false;
	if (resident && !lua_isnil(L, resident) && lua_toboolean(L, resident)) {
		key->push_back(':');
		if (!appendValue(L, resident, key))
			return false;
	}
	return key->size() <= 4096;
}

bool retryActive(FmVillageRetryContext &context, const std::string &key, double now)
{
	const auto found = context.deadlines.find(key);
	if (found == context.deadlines.end())
		return false;
	if (found->second <= now) {
		context.deadlines.erase(found);
		return false;
	}
	return true;
}
} // namespace

int ModApiFmVillagePlanning::l_native_village_retry_context(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(FmVillageRetryContext));
	new (storage) FmVillageRetryContext();
	if (luaL_newmetatable(L, FM_VILLAGE_RETRY_CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_retry_get(lua_State *L)
{
	auto *context = testContext(L, 1);
	size_t key_length = 0;
	const char *key = lua_tolstring(L, 2, &key_length);
	const double now = luaL_checknumber(L, 3);
	if (!context || !key || key_length == 0 || key_length > 4096 || !std::isfinite(now)) {
		lua_pushnil(L);
		return 1;
	}
	const auto found = context->deadlines.find(std::string(key, key_length));
	if (found == context->deadlines.end() || found->second <= now) {
		if (found != context->deadlines.end())
			context->deadlines.erase(found);
		lua_pushnil(L);
		return 1;
	}
	lua_pushnumber(L, found->second);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_retry_set(lua_State *L)
{
	auto *context = testContext(L, 1);
	size_t key_length = 0;
	const char *key = lua_tolstring(L, 2, &key_length);
	const double deadline = luaL_checknumber(L, 3);
	if (!context || !key || key_length == 0 || key_length > 4096 ||
			!std::isfinite(deadline) || deadline < 0.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	context->deadlines.insert_or_assign(std::string(key, key_length), deadline);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_retry_clear_prefix(lua_State *L)
{
	auto *context = testContext(L, 1);
	size_t prefix_length = 0;
	const char *prefix = lua_tolstring(L, 2, &prefix_length);
	if (!context || !prefix || prefix_length == 0 || prefix_length > 4096) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const std::string_view view(prefix, prefix_length);
	lua_Integer removed = 0;
	for (auto entry = context->deadlines.begin(); entry != context->deadlines.end();) {
		if (entry->first.compare(0, view.size(), view) == 0) {
			entry = context->deadlines.erase(entry);
			++removed;
		} else {
			++entry;
		}
	}
	lua_pushinteger(L, removed);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_retry_states(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (!context || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING || !lua_isnumber(L, 5) ||
			!std::isfinite(lua_tonumber(L, 5))) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 3);
	if (count > 512) {
		lua_pushnil(L);
		return 1;
	}
	const double now = lua_tonumber(L, 5);
	lua_newtable(L);
	const int results = lua_gettop(L);
	std::string shared_key, resident_key;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 3, static_cast<int>(i));
		if (!lua_istable(L, -1) || !makeJobKey(L, 2, -1, 4, &shared_key) ||
				!makeJobKey(L, 2, -1, 0, &resident_key)) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const bool shared_blocked = retryActive(*context, shared_key, now);
		const bool resident_blocked = retryActive(*context, resident_key, now);
		const bool blocked = shared_blocked || resident_blocked;
		lua_getfield(L, -1, "id");
		if (lua_type(L, -1) != LUA_TNUMBER && lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 3);
			lua_pushnil(L);
			return 1;
		}
		lua_pushboolean(L, blocked);
		lua_rawset(L, results);
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_retry_key(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::string key;
	if (!makeJobKey(L, 1, 2, lua_isnoneornil(L, 3) ? 0 : 3, &key)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, key.data(), key.size());
	return 1;
}
