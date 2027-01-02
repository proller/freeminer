// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/c_converter.h"
#include "lua_api/l_object.h"
#include "porting.h"
#include "server/serveractiveobject.h"
#include "serverenvironment.h"

namespace
{
constexpr const char *FM_MOB_ROUTE_CACHE_METATABLE = "freeminer.native_mob_route_cache";
constexpr std::size_t FM_MOB_ROUTE_CACHE_LIMIT = 128;
constexpr std::size_t FM_MOB_ROUTE_TARGET_LIMIT = 512;
constexpr std::size_t FM_MOB_ROUTE_BATCH_SIZE = 16;
constexpr double FM_MOB_ROUTE_CACHE_TTL = 30.0;
constexpr double FM_MOB_ROUTE_PENDING_TIMEOUT = 1.0;

struct RouteCacheEntry
{
	std::uint64_t request = 0;
	double expires = 0.0;
	double started = 0.0;
	std::string owner;
	bool complete = false;
	bool first_reachable = false;
	std::size_t batch_start = 0;
	std::size_t batch_end = 0;
	std::size_t selected_index = 0;
	v3pos_t origin;
	std::vector<v3pos_t> targets;
	std::vector<std::size_t> pending_indices;
	std::vector<double> costs;
};

struct RouteCacheContext
{
	std::size_t capacity = FM_MOB_ROUTE_CACHE_LIMIT;
	std::map<std::string, RouteCacheEntry> entries;
	std::unordered_map<std::string, std::string> owner_entries;
};

RouteCacheContext *testContext(lua_State *L, int index)
{
	return static_cast<RouteCacheContext *>(
			luaL_testudata(L, index, FM_MOB_ROUTE_CACHE_METATABLE));
}

int gcContext(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (context)
		context->~RouteCacheContext();
	return 0;
}

std::string routeKey(const v3pos_t &origin, const std::vector<v3pos_t> &targets,
		unsigned int max_jump, unsigned int max_drop, bool first_reachable)
{
	std::string key;
	key.reserve(64 + targets.size() * 32);
	auto append = [&key](pos_t value) {
		key.append(std::to_string(value));
		key.push_back(':');
	};
	append(static_cast<pos_t>(std::floor(origin.X + 0.5)));
	append(static_cast<pos_t>(std::floor(origin.Y + 0.5)));
	append(static_cast<pos_t>(std::floor(origin.Z + 0.5)));
	append(static_cast<pos_t>(max_jump));
	append(static_cast<pos_t>(max_drop));
	append(first_reachable ? 1 : 0);
	for (const v3pos_t &target : targets) {
		append(static_cast<pos_t>(std::floor(target.X + 0.5)));
		append(static_cast<pos_t>(std::floor(target.Y + 0.5)));
		append(static_cast<pos_t>(std::floor(target.Z + 0.5)));
	}
	return key;
}

bool readTargets(
		lua_State *L, int index, std::vector<v3pos_t> &targets, std::size_t limit)
{
	if (!lua_istable(L, index))
		return false;
	const std::size_t count = lua_objlen(L, index);
	if (count == 0 || count > limit)
		return false;
	targets.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, index, static_cast<int>(i));
		const bool valid = lua_istable(L, -1);
		if (valid)
			targets.push_back(check_v3pos(L, -1));
		lua_pop(L, 1);
		if (!valid)
			return false;
	}
	return true;
}

void pushResult(lua_State *L, const RouteCacheEntry &entry, bool first_reachable)
{
	if (first_reachable) {
		if (entry.selected_index) {
			lua_pushinteger(L, static_cast<lua_Integer>(entry.selected_index));
			return;
		}
		lua_pushboolean(L, false);
		return;
	}
	lua_createtable(L, static_cast<int>(entry.costs.size()), 0);
	for (std::size_t i = 0; i < entry.costs.size(); ++i) {
		lua_pushnumber(L, entry.costs[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
}

bool submitBatch(ServerEnvironment &env, RouteCacheEntry &entry, std::size_t start,
		const std::vector<std::size_t> *indices = nullptr)
{
	std::vector<v3pos_t> targets;
	if (indices) {
		targets.reserve(indices->size());
		for (const std::size_t index : *indices) {
			if (index >= entry.targets.size())
				return false;
			targets.push_back(entry.targets[index]);
		}
		entry.pending_indices = *indices;
	} else {
		entry.batch_start = start;
		entry.batch_end = std::min(start + FM_MOB_ROUTE_BATCH_SIZE, entry.targets.size());
		entry.pending_indices.clear();
		targets.reserve(entry.batch_end - start);
		for (std::size_t index = start; index < entry.batch_end; ++index) {
			targets.push_back(entry.targets[index]);
			entry.pending_indices.push_back(index);
		}
	}
	entry.request = env.getMobEnvironment().submitLuaMobGroundRouteCosts(
			entry.origin, targets, 1, 2);
	return entry.request != 0;
}

void pruneEntries(ServerEnvironment &env, RouteCacheContext &context, double now)
{
	for (auto it = context.entries.begin(); it != context.entries.end();) {
		if (it->second.expires <= now) {
			if (it->second.request)
				env.getMobEnvironment().cancelLuaMobGroundRouteCosts(it->second.request);
			if (!it->second.owner.empty())
				context.owner_entries.erase(it->second.owner);
			it = context.entries.erase(it);
		} else {
			++it;
		}
	}
}

void eraseEntry(ServerEnvironment &env, RouteCacheContext &context,
		std::map<std::string, RouteCacheEntry>::iterator entry, bool cancel_request)
{
	if (entry == context.entries.end())
		return;
	if (cancel_request && entry->second.request)
		env.getMobEnvironment().cancelLuaMobGroundRouteCosts(entry->second.request);
	if (!entry->second.owner.empty()) {
		auto owner_entry = context.owner_entries.find(entry->second.owner);
		if (owner_entry != context.owner_entries.end() &&
				owner_entry->second == entry->first)
			context.owner_entries.erase(owner_entry);
	}
	context.entries.erase(entry);
}

} // namespace

int ModApiFmMob::l_native_mob_route_cache_context(lua_State *L)
{
	const lua_Integer capacity =
			luaL_optinteger(L, 1, static_cast<lua_Integer>(FM_MOB_ROUTE_CACHE_LIMIT));
	if (capacity < 1 || capacity > 4096)
		throw LuaError("native_mob_route_cache_context: capacity out of range");
	void *storage = lua_newuserdata(L, sizeof(RouteCacheContext));
	auto *context = new (storage) RouteCacheContext();
	context->capacity = static_cast<std::size_t>(capacity);
	if (luaL_newmetatable(L, FM_MOB_ROUTE_CACHE_METATABLE)) {
		lua_pushcfunction(L, gcContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_route_cache_query(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testContext(L, 1);
	if (!env || !context || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const bool first_reachable = lua_toboolean(L, 4) != 0;
	const v3pos_t origin = check_v3pos(L, 2);
	std::vector<v3pos_t> targets;
	const std::size_t target_limit =
			first_reachable ? FM_MOB_ROUTE_TARGET_LIMIT : FM_MOB_ROUTE_BATCH_SIZE;
	if (!readTargets(L, 3, targets, target_limit)) {
		lua_pushnil(L);
		return 1;
	}
	constexpr unsigned int max_jump = 1;
	constexpr unsigned int max_drop = 2;
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	pruneEntries(*env, *context, now);
	const std::string route_key =
			routeKey(origin, targets, max_jump, max_drop, first_reachable);
	const std::string owner = "position:" + std::to_string(origin.X) + ":" +
							  std::to_string(origin.Y) + ":" + std::to_string(origin.Z);
	const std::string key = owner + "|" + route_key;
	auto owner_entry = context->owner_entries.find(owner);
	if (owner_entry != context->owner_entries.end() && owner_entry->second != key) {
		auto previous = context->entries.find(owner_entry->second);
		if (previous != context->entries.end()) {
			eraseEntry(*env, *context, previous, true);
		}
	}
	auto found = context->entries.find(key);
	if (found == context->entries.end()) {
		if (context->entries.size() >= context->capacity) {
			auto oldest = context->entries.end();
			for (auto it = context->entries.begin(); it != context->entries.end(); ++it) {
				if (it->second.request && context->capacity != 1)
					continue;
				if (oldest == context->entries.end() ||
						it->second.expires < oldest->second.expires)
					oldest = it;
			}
			if (oldest == context->entries.end()) {
				lua_pushnil(L);
				return 1;
			}
			eraseEntry(*env, *context, oldest, true);
		}
		RouteCacheEntry entry;
		entry.expires = now + FM_MOB_ROUTE_CACHE_TTL;
		entry.started = now;
		entry.owner = owner;
		entry.first_reachable = first_reachable;
		entry.origin = origin;
		entry.targets = targets;
		entry.costs.assign(targets.size(), -2.0);
		if (!submitBatch(*env, entry, 0)) {
			lua_pushnil(L);
			return 1;
		}
		context->entries.emplace(key, std::move(entry));
		context->owner_entries[owner] = key;
		lua_pushnil(L);
		lua_pushliteral(L, "pending");
		return 2;
	}

	RouteCacheEntry &entry = found->second;
	if (!entry.complete && entry.request) {
		std::vector<std::int64_t> raw_costs;
		const auto status = env->getMobEnvironment().pollLuaMobGroundRouteCosts(
				entry.request, &raw_costs);
		if (status == FmMobEnvironment::LuaMobRoutePoll::Pending) {
			if (now - entry.started >= FM_MOB_ROUTE_PENDING_TIMEOUT) {
				eraseEntry(*env, *context, found, true);
				lua_pushnil(L);
				lua_pushliteral(L, "timeout");
				return 2;
			}
			lua_pushnil(L);
			lua_pushliteral(L, "pending");
			return 2;
		}
		entry.request = 0;
		if (status != FmMobEnvironment::LuaMobRoutePoll::Ready &&
				status != FmMobEnvironment::LuaMobRoutePoll::Partial) {
			eraseEntry(*env, *context, found, false);
			lua_pushnil(L);
			lua_pushliteral(L, "failed");
			return 2;
		}
		if (raw_costs.size() != entry.pending_indices.size()) {
			eraseEntry(*env, *context, found, false);
			lua_pushnil(L);
			lua_pushliteral(L, "failed");
			return 2;
		}
		std::vector<std::size_t> unresolved;
		bool valid = true;
		for (std::size_t i = 0; i < raw_costs.size(); ++i) {
			const std::int64_t cost = raw_costs[i];
			const std::size_t target_index = entry.pending_indices[i];
			if (target_index >= entry.targets.size() || cost < -2 || cost > 8192 ||
					(cost >= 0 && cost % 2 != 0)) {
				valid = false;
				break;
			}
			if (cost == -2) {
				unresolved.push_back(target_index);
			} else {
				entry.costs[target_index] = cost == -1 ? -1.0 : cost / 2.0;
			}
		}
		if (!valid) {
			eraseEntry(*env, *context, found, false);
			lua_pushnil(L);
			lua_pushliteral(L, "failed");
			return 2;
		}
		if (!unresolved.empty()) {
			if (!submitBatch(*env, entry, entry.batch_end, &unresolved)) {
				eraseEntry(*env, *context, found, false);
				lua_pushnil(L);
				lua_pushliteral(L, "failed");
				return 2;
			}
			lua_pushnil(L);
			lua_pushliteral(L, "pending");
			return 2;
		}
		entry.pending_indices.clear();
		if (entry.first_reachable) {
			for (std::size_t i = entry.batch_start; i < entry.batch_end; ++i) {
				if (entry.costs[i] >= 0.0) {
					entry.selected_index = i + 1;
					entry.complete = true;
					break;
				}
			}
		}
		if (!entry.complete && entry.first_reachable &&
				entry.batch_end < entry.targets.size()) {
			if (!submitBatch(*env, entry, entry.batch_end)) {
				eraseEntry(*env, *context, found, false);
				lua_pushnil(L);
				lua_pushliteral(L, "failed");
				return 2;
			}
			lua_pushnil(L);
			lua_pushliteral(L, "pending");
			return 2;
		}
		entry.complete = true;
	}
	if (!entry.complete) {
		lua_pushnil(L);
		lua_pushliteral(L, "pending");
		return 2;
	}
	pushResult(L, entry, first_reachable);
	eraseEntry(*env, *context, found, false);
	return 1;
}

int ModApiFmMob::l_native_mob_route_cache_clear(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testContext(L, 1);
	if (!env || !context) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (lua_gettop(L) >= 2 && !lua_isnil(L, 2)) {
		ObjectRef *object_ref = checkObject<ObjectRef>(L, 2);
		ServerActiveObject *object =
				object_ref ? ObjectRef::getobject(object_ref) : nullptr;
		if (object) {
			const std::string owner = object->getGUID();
			auto owner_entry = context->owner_entries.find(owner);
			if (owner_entry != context->owner_entries.end()) {
				auto entry = context->entries.find(owner_entry->second);
				if (entry != context->entries.end())
					eraseEntry(*env, *context, entry, true);
				else
					context->owner_entries.erase(owner_entry);
			}
		}
	} else {
		for (const auto &entry : context->entries) {
			if (entry.second.request)
				env->getMobEnvironment().cancelLuaMobGroundRouteCosts(
						entry.second.request);
		}
		context->entries.clear();
		context->owner_entries.clear();
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_route_cache_api(lua_State *L)
{
	luaL_checkstack(L, 16, "native mob route cache API stack");
	auto make_context = [&](lua_Integer capacity) {
		lua_pushcfunction(L, l_native_mob_route_cache_context);
		lua_pushinteger(L, capacity);
		if (lua_pcall(L, 1, 1, 0) != 0) {
			lua_pop(L, 1);
			lua_pushnil(L);
		}
	};
	make_context(128);
	const int general_context = lua_gettop(L);
	make_context(512);
	const int single_context = lua_gettop(L);
	lua_createtable(L, 0, 2);
	const int api = lua_gettop(L);
	lua_pushvalue(L, general_context);
	lua_pushcclosure(L, l_native_mob_route_cache_api_costs, 1);
	lua_setfield(L, api, "costs");
	lua_pushvalue(L, general_context);
	lua_pushvalue(L, single_context);
	lua_pushcclosure(L, l_native_mob_route_cache_api_ready, 2);
	lua_setfield(L, api, "ready");
	return 1;
}

int ModApiFmMob::l_native_mob_route_cache_api_costs(lua_State *L)
{
	luaL_checkstack(L, 20, "native mob route cache costs stack");
	if (lua_isnil(L, lua_upvalueindex(1)) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	const bool first_reachable = lua_toboolean(L, 3) != 0;
	const int count = lua_objlen(L, 2);
	if (!first_reachable || count <= 512) {
		lua_pushcfunction(L, l_native_mob_route_cache_query);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		lua_pushboolean(L, first_reachable);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			lua_settop(L, base);
			lua_pushnil(L);
		}
		return 1;
	}
	for (int first = 1; first <= count; first += 512) {
		const int last = std::min(count, first + 511);
		lua_createtable(L, last - first + 1, 0);
		const int batch = lua_gettop(L);
		for (int index = first; index <= last; ++index) {
			lua_rawgeti(L, 2, index);
			lua_rawseti(L, batch, index - first + 1);
		}
		lua_pushcfunction(L, l_native_mob_route_cache_query);
		lua_pushvalue(L, lua_upvalueindex(1));
		lua_pushvalue(L, 1);
		lua_pushvalue(L, batch);
		lua_pushboolean(L, true);
		if (lua_pcall(L, 4, 1, 0) != 0) {
			lua_settop(L, base);
			lua_pushnil(L);
			return 1;
		}
		if (lua_isnil(L, -1)) {
			lua_settop(L, base);
			lua_pushnil(L);
			return 1;
		}
		if (lua_isnumber(L, -1)) {
			const lua_Number selected = lua_tonumber(L, -1);
			lua_settop(L, base);
			lua_pushnumber(L, first + selected - 1);
			return 1;
		}
		lua_settop(L, base);
	}
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_route_cache_api_ready(lua_State *L)
{
	luaL_checkstack(L, 20, "native mob route cache readiness stack");
	if (lua_isnil(L, lua_upvalueindex(2)) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, 2);
	lua_rawseti(L, -2, 1);
	const int targets = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_route_cache_query);
	lua_pushvalue(L, lua_upvalueindex(2));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, targets);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 4, 1, 0) == 0 && lua_isnumber(L, -1) && lua_tonumber(L, -1) == 1.0) {
		lua_settop(L, base);
		lua_pushboolean(L, true);
		return 1;
	}
	lua_settop(L, base);
	if (lua_isnil(L, lua_upvalueindex(1))) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, 2);
	lua_rawseti(L, -2, 1);
	const int fallback_targets = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_route_cache_query);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	lua_pushvalue(L, fallback_targets);
	lua_pushboolean(L, false);
	if (lua_pcall(L, 4, 1, 0) == 0 && lua_istable(L, -1)) {
		lua_rawgeti(L, -1, 1);
		const bool ready = lua_isnumber(L, -1) && lua_tonumber(L, -1) >= 0.0;
		lua_settop(L, base);
		lua_pushboolean(L, ready);
		return 1;
	}
	lua_settop(L, base);
	lua_pushboolean(L, false);
	return 1;
}
