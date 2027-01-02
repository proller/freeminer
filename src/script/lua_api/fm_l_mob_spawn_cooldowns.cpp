// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_cooldowns.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
constexpr const char *FM_MOB_SPAWN_COOLDOWN_METATABLE =
		"freeminer.mob_spawn_cooldown_context";

struct TransparentStringHash
{
	using is_transparent = void;

	std::size_t operator()(std::string_view value) const noexcept
	{
		return std::hash<std::string_view>{}(value);
	}
	std::size_t operator()(const std::string &value) const noexcept
	{
		return operator()(std::string_view(value));
	}
};

struct TransparentStringEqual
{
	using is_transparent = void;
	bool operator()(std::string_view left, std::string_view right) const noexcept
	{
		return left == right;
	}
};

struct FmMobSpawnCooldownContext
{
	using Entry = std::pair<double, std::string>;
	std::set<Entry> ordered;
	std::unordered_map<std::string, std::set<Entry>::iterator, TransparentStringHash,
			TransparentStringEqual>
			entries;
	bool dirty = false;
	double save_elapsed = 0.0;
};

FmMobSpawnCooldownContext *testContext(lua_State *L, int index)
{
	if (!lua_isuserdata(L, index) || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, FM_MOB_SPAWN_COOLDOWN_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches ? static_cast<FmMobSpawnCooldownContext *>(lua_touserdata(L, index))
				   : nullptr;
}

int gcContext(lua_State *L)
{
	auto *context = static_cast<FmMobSpawnCooldownContext *>(lua_touserdata(L, 1));
	if (context)
		context->~FmMobSpawnCooldownContext();
	return 0;
}

void erase(FmMobSpawnCooldownContext &context, FmMobSpawnCooldownContext::Entry entry)
{
	const auto found = context.entries.find(entry.second);
	if (found != context.entries.end()) {
		context.ordered.erase(found->second);
		context.entries.erase(found);
	}
}

std::size_t prune(FmMobSpawnCooldownContext &context, double now)
{
	std::size_t removed = 0;
	while (!context.ordered.empty() && context.ordered.begin()->first <= now) {
		const auto expired = *context.ordered.begin();
		erase(context, expired);
		++removed;
	}
	if (removed > 0)
		context.dirty = true;
	return removed;
}

void add(FmMobSpawnCooldownContext &context, const std::string &key, double expires)
{
	erase(context, {expires, key});
	const auto inserted = context.ordered.emplace(expires, key).first;
	context.entries.emplace(key, inserted);
}

using CooldownCandidate = std::pair<double, std::string>;

std::vector<CooldownCandidate> collectCandidates(
		lua_State *L, int table, double now, std::size_t capacity, std::size_t &rejected)
{
	std::vector<CooldownCandidate> candidates;
	rejected = 0;
	lua_pushnil(L);
	while (lua_next(L, table) != 0) {
		std::size_t key_length = 0;
		const char *key = lua_type(L, -2) == LUA_TSTRING
								  ? lua_tolstring(L, -2, &key_length)
								  : nullptr;
		const double expires = lua_tonumber(L, -1);
		if (key && key_length <= 128 && lua_type(L, -1) == LUA_TNUMBER &&
				std::isfinite(expires) && expires > now && expires <= now + 604800.0) {
			candidates.emplace_back(expires, std::string(key, key_length));
		} else {
			++rejected;
		}
		lua_pop(L, 1);
	}
	std::sort(candidates.begin(), candidates.end(),
			[](const CooldownCandidate &a, const CooldownCandidate &b) {
				if (a.first != b.first)
					return a.first > b.first;
				return a.second < b.second;
			});
	if (candidates.size() > capacity) {
		rejected += candidates.size() - capacity;
		candidates.resize(capacity);
	}
	return candidates;
}

void pushContext(lua_State *L, FmMobSpawnCooldownContext context)
{
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnCooldownContext));
	new (storage) FmMobSpawnCooldownContext(std::move(context));
	if (luaL_newmetatable(L, FM_MOB_SPAWN_COOLDOWN_METATABLE)) {
		lua_pushcfunction(L, gcContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
}
}

namespace fm_mob_spawn_cooldowns
{

bool isContext(lua_State *L, int index)
{
	return testContext(L, index) != nullptr;
}

std::optional<bool> contains(lua_State *L, int index, std::string_view key)
{
	auto *context = testContext(L, index);
	if (!context)
		return std::nullopt;
	return context->entries.find(key) != context->entries.end();
}

} // namespace fm_mob_spawn_cooldowns

int ModApiFmMob::l_native_mob_spawn_cooldown_context(lua_State *L)
{
	FmMobSpawnCooldownContext context;
	if (lua_istable(L, 1)) {
		lua_pushnil(L);
		while (lua_next(L, 1) != 0) {
			if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 2);
				lua_pushnil(L);
				return 1;
			}
			std::size_t key_length = 0;
			const char *key_text = lua_tolstring(L, -2, &key_length);
			const double expires = lua_tonumber(L, -1);
			if (!key_text || key_length > 128 || !std::isfinite(expires) ||
					context.entries.size() >= 4096) {
				lua_pop(L, 2);
				lua_pushnil(L);
				return 1;
			}
			const std::string key(key_text, key_length);
			if (context.entries.find(key) != context.entries.end()) {
				lua_pop(L, 2);
				lua_pushnil(L);
				return 1;
			}
			add(context, key, expires);
			lua_pop(L, 1);
		}
	}
	pushContext(L, std::move(context));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_filter(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const double now = luaL_checknumber(L, 2);
	const lua_Integer capacity = luaL_checkinteger(L, 3);
	if (!std::isfinite(now) || capacity < 1 || capacity > 4096) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t rejected = 0;
	const auto candidates =
			collectCandidates(L, 1, now, static_cast<std::size_t>(capacity), rejected);
	lua_createtable(L, 0, static_cast<int>(candidates.size()));
	const int filtered = lua_gettop(L);
	for (const CooldownCandidate &candidate : candidates) {
		lua_pushlstring(L, candidate.second.data(), candidate.second.size());
		lua_pushnumber(L, candidate.first);
		lua_rawset(L, filtered);
	}
	lua_pushinteger(L, static_cast<lua_Integer>(candidates.size()));
	lua_pushinteger(L, static_cast<lua_Integer>(rejected));
	return 3;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_prune(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double now = luaL_checknumber(L, 2);
	if (!context || !std::isfinite(now)) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t removed = prune(*context, now);
	lua_pushinteger(L, static_cast<lua_Integer>(removed));
	lua_pushinteger(L, static_cast<lua_Integer>(context->entries.size()));
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_store(lua_State *L)
{
	auto *context = testContext(L, 1);
	luaL_checktype(L, 2, LUA_TSTRING);
	const double expires = luaL_checknumber(L, 3);
	const double now = luaL_checknumber(L, 4);
	const lua_Integer capacity = luaL_checkinteger(L, 5);
	if (!context || !std::isfinite(expires) || !std::isfinite(now) || capacity < 1 ||
			capacity > 4096) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t key_length = 0;
	const char *key_text = lua_tolstring(L, 2, &key_length);
	if (!key_text || key_length > 128) {
		lua_pushnil(L);
		return 1;
	}
	const std::string key(key_text, key_length);
	std::size_t removed = prune(*context, now);
	if (context->entries.find(key) == context->entries.end() &&
			context->entries.size() >= static_cast<std::size_t>(capacity)) {
		const auto oldest = *context->ordered.begin();
		erase(*context, oldest);
		++removed;
	}
	add(*context, key, expires);
	context->dirty = true;
	lua_pushinteger(L, static_cast<lua_Integer>(context->entries.size()));
	lua_pushinteger(L, static_cast<lua_Integer>(removed));
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_remove(lua_State *L)
{
	auto *context = testContext(L, 1);
	luaL_checktype(L, 2, LUA_TSTRING);
	if (!context) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t key_length = 0;
	const char *key_text = lua_tolstring(L, 2, &key_length);
	const std::string key(key_text, key_length);
	const auto found = context->entries.find(key);
	const bool removed = found != context->entries.end();
	if (removed) {
		context->ordered.erase(found->second);
		context->entries.erase(found);
		context->dirty = true;
	}
	lua_pushinteger(L, static_cast<lua_Integer>(context->entries.size()));
	lua_pushboolean(L, removed);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_load(lua_State *L)
{
	const int base = lua_gettop(L);
	int raw_ref = LUA_NOREF;
	auto fail = [&](const char *reason) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		if (raw_ref == LUA_NOREF)
			lua_pushnil(L);
		else
			lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
		lua_pushstring(L, reason);
		if (raw_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, raw_ref);
		return 5;
	};
	if (lua_isnoneornil(L, 1) || !lua_isnumber(L, 2) || !lua_isnumber(L, 3))
		return fail("invalid_arguments");
	lua_getfield(L, 1, "get_string");
	if (!lua_isfunction(L, -1))
		return fail("storage_read_failed");
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "spawn_cooldowns_v1");
	if (lua_pcall(L, 2, 1, 0) != 0)
		return fail("storage_read_failed");
	if (lua_type(L, -1) != LUA_TSTRING)
		return fail("invalid_storage");
	const std::size_t raw_size = lua_objlen(L, -1);
	lua_pushvalue(L, -1);
	raw_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	if (raw_size > 1048576)
		return fail("oversized");
	if (raw_size == 0) {
		lua_settop(L, base);
		pushContext(L, {});
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
		lua_pushnil(L);
		luaL_unref(L, LUA_REGISTRYINDEX, raw_ref);
		return 5;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	if (!lua_isfunction(L, -1))
		return fail("deserialize_unavailable");
	lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return fail("malformed");
	const int decoded = lua_gettop(L);
	const double now = lua_tonumber(L, 2);
	const lua_Integer capacity = lua_tointeger(L, 3);
	if (!std::isfinite(now) || capacity < 1 || capacity > 4096)
		return fail("filter_failed");
	std::size_t rejected = 0;
	const auto candidates = collectCandidates(
			L, decoded, now, static_cast<std::size_t>(capacity), rejected);
	FmMobSpawnCooldownContext context;
	for (const auto &candidate : candidates)
		add(context, candidate.second, candidate.first);
	lua_settop(L, base);
	pushContext(L, std::move(context));
	lua_pushinteger(L, static_cast<lua_Integer>(candidates.size()));
	lua_pushinteger(L, static_cast<lua_Integer>(rejected));
	lua_rawgeti(L, LUA_REGISTRYINDEX, raw_ref);
	lua_pushnil(L);
	luaL_unref(L, LUA_REGISTRYINDEX, raw_ref);
	return 5;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_save(lua_State *L)
{
	const int base = lua_gettop(L);
	auto *context = testContext(L, 2);
	if (lua_isnoneornil(L, 1) || !context) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid_arguments");
		return 2;
	}
	lua_createtable(L, 0, static_cast<int>(context->entries.size()));
	const int cooldowns = lua_gettop(L);
	for (const auto &entry : context->ordered) {
		lua_pushlstring(L, entry.second.data(), entry.second.size());
		lua_pushnumber(L, entry.first);
		lua_rawset(L, cooldowns);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "serialize_unavailable");
		return 2;
	}
	lua_pushvalue(L, cooldowns);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "serialization_failed");
		return 2;
	}
	const int serialized = lua_gettop(L);
	lua_getfield(L, 1, "set_string");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "storage_write_failed");
		return 2;
	}
	lua_pushvalue(L, 1);
	lua_pushliteral(L, "spawn_cooldowns_v1");
	lua_pushvalue(L, serialized);
	const bool write_call_ok = lua_pcall(L, 3, 1, 0) == 0;
	const bool accepted =
			write_call_ok && !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	if (accepted) {
		context->dirty = false;
		context->save_elapsed = 0.0;
	}
	lua_settop(L, base);
	lua_pushboolean(L, accepted);
	if (accepted)
		lua_pushnil(L);
	else
		lua_pushliteral(L, "storage_write_failed");
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_save_due(lua_State *L)
{
	auto *context = testContext(L, 1);
	const double dtime = luaL_checknumber(L, 2);
	if (!context || !std::isfinite(dtime) || dtime < 0.0 || !context->dirty) {
		lua_pushboolean(L, false);
		return 1;
	}
	context->save_elapsed += std::min(dtime, 1.0);
	if (!std::isfinite(context->save_elapsed))
		context->save_elapsed = 0.0;
	lua_pushboolean(L, context->save_elapsed >= 60.0);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_cooldown_recover(lua_State *L)
{
	const int base = lua_gettop(L);
	auto result = [&](bool success, const std::string &key, const char *failure) {
		lua_settop(L, base);
		lua_pushboolean(L, success);
		if (success)
			lua_pushlstring(L, key.data(), key.size());
		else
			lua_pushnil(L);
		if (failure)
			lua_pushstring(L, failure);
		else
			lua_pushnil(L);
		return 3;
	};
	if (lua_isnoneornil(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3))
		return result(false, {}, "reserve_failed");
	const double now = lua_tonumber(L, 3);
	const double archive_time = std::floor(now);
	if (!std::isfinite(now) ||
			archive_time <
					static_cast<double>(std::numeric_limits<std::int64_t>::min()) ||
			archive_time >=
					-static_cast<double>(std::numeric_limits<std::int64_t>::min()))
		return result(false, {}, "reserve_failed");
	const std::string archive_key =
			"spawn_cooldowns_quarantine_" +
			std::to_string(static_cast<std::int64_t>(archive_time));
	std::size_t raw_length = 0;
	const char *raw_text = lua_tolstring(L, 2, &raw_length);
	const std::string raw(raw_text, raw_length);
	auto read_string = [&](const std::string &key, std::string &value) {
		lua_settop(L, base);
		lua_getfield(L, 1, "get_string");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, 1);
		lua_pushlstring(L, key.data(), key.size());
		if (lua_pcall(L, 2, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
			return false;
		std::size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		value.assign(text, length);
		return true;
	};
	auto write_string = [&](const std::string &key, const std::string &value) {
		lua_settop(L, base);
		lua_getfield(L, 1, "set_string");
		if (!lua_isfunction(L, -1))
			return false;
		lua_pushvalue(L, 1);
		lua_pushlstring(L, key.data(), key.size());
		lua_pushlstring(L, value.data(), value.size());
		if (lua_pcall(L, 3, 1, 0) != 0)
			return false;
		return !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	};
	std::string existing;
	if (!read_string(archive_key, existing) || (!existing.empty() && existing != raw))
		return result(false, {}, "reserve_failed");
	if (existing.empty() && !write_string(archive_key, raw))
		return result(false, {}, "archive_unverified");
	std::string archived;
	if (!read_string(archive_key, archived) || archived != raw)
		return result(false, {}, "archive_unverified");
	if (!write_string("spawn_cooldowns_v1", ""))
		return result(false, {}, "clear_unverified");
	std::string cleared;
	if (!read_string("spawn_cooldowns_v1", cleared) || !cleared.empty())
		return result(false, {}, "clear_unverified");
	return result(true, archive_key, nullptr);
}
