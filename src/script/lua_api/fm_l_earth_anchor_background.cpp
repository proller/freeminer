// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_anchor_selection_common.h"

int ModApiFmMob::l_native_earth_anchor_background_queue(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth anchor background queue stack");
	luaL_checktype(L, 1, LUA_TTABLE);	 // Player positions.
	luaL_checktype(L, 5, LUA_TTABLE);	 // Deferred retries.
	luaL_checktype(L, 6, LUA_TFUNCTION); // Cache lookup.
	const lua_Integer chunksize = luaL_checkinteger(L, 3);
	const lua_Integer radius = luaL_checkinteger(L, 4);
	if (chunksize < 1 || chunksize > 64 || radius < 0 || radius > 10) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer span = chunksize * 16;
	const int player_count = lua_objlen(L, 1);
	lua_Integer cursor = luaL_checkinteger(L, 2);
	if (player_count == 0) {
		lua_pushnil(L);
		return 1;
	}
	cursor = (cursor % player_count + player_count) % player_count;
	v3opos_t center;
	bool found_center = false;
	for (int offset = 0; offset < player_count; ++offset) {
		const int index = (cursor + offset) % player_count + 1;
		lua_rawgeti(L, 1, index);
		if (lua_istable(L, -1)) {
			const int position_index = lua_gettop(L);
			lua_getfield(L, position_index, "x");
			const double px = luaL_checknumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, position_index, "y");
			const double py = luaL_checknumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, position_index, "z");
			const double pz = luaL_checknumber(L, -1);
			lua_pop(L, 1);
			lua_pop(L, 1);
			auto chunk_min = [chunksize, span](double value) -> s64 {
				const double block = std::floor(value / 16.0);
				const double offset = -std::floor(chunksize / 2.0);
				return static_cast<s64>(
						(std::floor((block - offset) / chunksize) * chunksize + offset) *
						span);
			};
			center.X = chunk_min(px);
			center.Y = chunk_min(py);
			center.Z = chunk_min(pz);
			cursor = index - 1;
			found_center = true;
			break;
		}
		lua_pop(L, 1);
	}
	if (!found_center) {
		lua_pushnil(L);
		return 1;
	}
	struct QueuedChunk
	{
		v3opos_t position;
		int distance;
	};
	std::vector<QueuedChunk> queue;
	std::unordered_set<std::string> included, claimed;
	auto key_for = [](const v3opos_t &p) {
		return std::to_string(p.X) + ":" + std::to_string(p.Y) + ":" +
			   std::to_string(p.Z);
	};
	auto cached = [&](const std::string &key) {
		lua_pushvalue(L, 6);
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		const bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	const double now = luaL_checknumber(L, 7);
	for (int i = 1, count = lua_objlen(L, 5); i <= count; ++i) {
		lua_rawgeti(L, 5, i);
		const int retry = lua_gettop(L);
		lua_getfield(L, retry, "position");
		const v3opos_t p = check_v3o(L, -1);
		lua_pop(L, 1);
		const std::string key = key_for(p);
		if (cached(key)) {
			included.insert(key);
			claimed.insert(key);
		} else {
			included.insert(key);
			lua_getfield(L, retry, "retry_after");
			const bool due = lua_tonumber(L, -1) <= now;
			lua_pop(L, 1);
			if (due) {
				queue.push_back({p, -1});
				claimed.insert(key);
			}
		}
		lua_pop(L, 1);
	}
	for (lua_Integer dx = -radius; dx <= radius; ++dx) {
		for (lua_Integer dz = -radius; dz <= radius; ++dz) {
			const v3opos_t p(center.X + dx * span, center.Y, center.Z + dz * span);
			const std::string key = key_for(p);
			if (included.count(key) == 0 && !cached(key)) {
				queue.push_back({p, static_cast<int>(dx * dx + dz * dz)});
				included.insert(key);
			}
		}
	}
	std::sort(queue.begin(), queue.end(), [](const QueuedChunk &a, const QueuedChunk &b) {
		return std::tie(a.distance, a.position.X, a.position.Z) <
			   std::tie(b.distance, b.position.X, b.position.Z);
	});
	if (queue.size() > 64)
		queue.resize(64);
	lua_createtable(L, queue.size(), 0);
	const int out_queue = lua_gettop(L);
	for (size_t i = 0; i < queue.size(); ++i) {
		lua_createtable(L, 0, 4);
		for (const auto &[name, value] :
				{std::pair<const char *, s64>{"x", queue[i].position.X},
						{"y", queue[i].position.Y}, {"z", queue[i].position.Z}}) {
			lua_pushnumber(L, value);
			lua_setfield(L, -2, name);
		}
		lua_pushinteger(L, 0);
		lua_setfield(L, -2, "attempts");
		lua_rawseti(L, out_queue, i + 1);
	}
	lua_createtable(L, lua_objlen(L, 5), 0);
	const int out_retries = lua_gettop(L);
	int out = 0;
	for (int i = 1, count = lua_objlen(L, 5); i <= count; ++i) {
		lua_rawgeti(L, 5, i);
		lua_getfield(L, -1, "position");
		const v3opos_t p = check_v3o(L, -1);
		lua_pop(L, 1);
		if (claimed.count(key_for(p)) == 0)
			lua_rawseti(L, out_retries, ++out);
		else
			lua_pop(L, 1);
	}
	lua_pushinteger(L, cursor);
	return 3;
}

int ModApiFmMob::l_native_earth_anchor_background_fail(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Batch.
	luaL_checktype(L, 2, LUA_TTABLE); // Deferred retries.
	const double now = luaL_checknumber(L, 3);
	const lua_Integer max_attempts = luaL_checkinteger(L, 4);
	const double retry_delay = luaL_checknumber(L, 5);
	const lua_Integer retry_limit = luaL_checkinteger(L, 6);
	lua_getfield(L, 1, "queue");
	const int queue = lua_gettop(L);
	lua_getfield(L, 1, "next_index");
	const int index = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	lua_rawgeti(L, queue, index);
	const int position = lua_gettop(L);
	const v3opos_t p = check_v3o(L, position);
	auto key_for = [](const v3opos_t &point) {
		return std::to_string(point.X) + ":" + std::to_string(point.Y) + ":" +
			   std::to_string(point.Z);
	};
	lua_getfield(L, position, "attempts");
	const lua_Integer attempts = (lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0) + 1;
	lua_pop(L, 1);
	lua_pushinteger(L, attempts);
	lua_setfield(L, position, "attempts");
	lua_getfield(L, 1, "failed");
	const lua_Integer failed = lua_isnumber(L, -1) ? lua_tointeger(L, -1) + 1 : 1;
	lua_pop(L, 1);
	std::string evicted_key;
	if (attempts >= max_attempts) {
		const std::string retry_key = key_for(p);
		int retry_index = 0;
		for (int i = 1, count = lua_objlen(L, 2); i <= count; ++i) {
			lua_rawgeti(L, 2, i);
			lua_getfield(L, -1, "position");
			const v3opos_t old = check_v3o(L, -1);
			lua_pop(L, 2);
			if (key_for(old) == retry_key) {
				retry_index = i;
				break;
			}
		}
		if (retry_index == 0) {
			const int count = lua_objlen(L, 2);
			if (count < retry_limit) {
				retry_index = count + 1;
			} else if (count > 0) {
				double soonest = std::numeric_limits<double>::infinity();
				for (int i = 1; i <= count; ++i) {
					lua_rawgeti(L, 2, i);
					lua_getfield(L, -1, "retry_after");
					const double retry_after = lua_tonumber(L, -1);
					lua_pop(L, 1);
					if (retry_after < soonest) {
						soonest = retry_after;
						retry_index = i;
						lua_getfield(L, -1, "position");
						const v3opos_t old = check_v3o(L, -1);
						lua_pop(L, 1);
						evicted_key = key_for(old);
					}
					lua_pop(L, 1);
				}
			}
		}
		if (retry_index > 0) {
			lua_createtable(L, 0, 2);
			lua_createtable(L, 0, 3);
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, position, axis);
				lua_setfield(L, -2, axis);
			}
			lua_setfield(L, -2, "position");
			lua_pushnumber(L, now + retry_delay);
			lua_setfield(L, -2, "retry_after");
			lua_rawseti(L, 2, retry_index);
		}
		lua_pushinteger(L, failed);
		lua_setfield(L, 1, "failed");
		lua_getfield(L, 1, "next_index");
		lua_pushinteger(L, lua_tointeger(L, -1) + 1);
		lua_remove(L, -2);
		lua_setfield(L, 1, "next_index");
	} else {
		lua_pushinteger(L, failed - 1);
		lua_setfield(L, 1, "failed");
	}
	lua_pushnil(L);
	lua_setfield(L, 1, "active");
	lua_pushboolean(L, true);
	lua_setfield(L, 1, "persist_dirty");
	lua_pushnumber(L, now + 2);
	lua_setfield(L, 1, "next_attempt");
	lua_pop(L, 2); // Position and queue.
	if (evicted_key.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, evicted_key.data(), evicted_key.size());
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_background_result(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Batch.
	luaL_checktype(L, 2, LUA_TTABLE); // Worker result.
	const lua_Integer chunksize = luaL_checkinteger(L, 3);
	luaL_checktype(L, 4, LUA_TFUNCTION); // Accept-anchor callback.
	const double now = luaL_checknumber(L, 5);
	auto return_status = [L](const char *status, const std::string &detail) {
		lua_pushstring(L, status);
		if (detail.empty())
			lua_pushnil(L);
		else
			lua_pushlstring(L, detail.data(), detail.size());
		return 2;
	};
	lua_getfield(L, 2, "error");
	if (lua_toboolean(L, -1)) {
		size_t length = 0;
		const char *error = lua_tolstring(L, -1, &length);
		const std::string detail =
				error ? std::string(error, length) : "anchor rebuild worker failed";
		lua_pop(L, 1);
		return return_status("failed", detail);
	}
	lua_pop(L, 1);
	lua_getfield(L, 2, "minp");
	const int minp = lua_gettop(L);
	lua_getfield(L, 2, "maxp");
	const int maxp = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_anchor_valid_bounds);
	lua_pushvalue(L, minp);
	lua_pushvalue(L, maxp);
	lua_call(L, 2, 1);
	const bool bounds_valid = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!bounds_valid) {
		lua_pop(L, 2);
		return return_status("failed", "invalid result bounds");
	}
	const v3opos_t result_min = check_v3o(L, minp);
	const v3opos_t result_max = check_v3o(L, maxp);
	lua_getfield(L, 1, "queue");
	const int queue = lua_gettop(L);
	lua_getfield(L, 1, "next_index");
	const int index = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	lua_rawgeti(L, queue, index);
	const v3opos_t requested = check_v3o(L, -1);
	lua_pop(L, 1);
	const lua_Integer span = chunksize * 16;
	if (chunksize < 1 || chunksize > 64 || result_min.X != requested.X ||
			result_min.Y != requested.Y || result_min.Z != requested.Z ||
			result_max.X != result_min.X + span - 1 ||
			result_max.Y != result_min.Y + span - 1 ||
			result_max.Z != result_min.Z + span - 1) {
		lua_pop(L, 3); // Queue, minp, maxp.
		return return_status(
				"failed", "rebuild result does not match the requested mapgen chunk");
	}
	lua_createtable(L, 0, 2);
	const int anchor_batch = lua_gettop(L);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "version");
	lua_getfield(L, 2, "anchors");
	lua_setfield(L, -2, "anchors");
	lua_pushvalue(L, 4);
	lua_pushvalue(L, minp);
	lua_pushvalue(L, maxp);
	lua_pushvalue(L, anchor_batch);
	lua_call(L, 3, 2);
	lua_remove(L, anchor_batch);
	const bool accepted = lua_toboolean(L, -2);
	std::string rejection;
	if (!accepted) {
		size_t length = 0;
		const char *message = lua_tolstring(L, -1, &length);
		rejection = message ? std::string(message, length) : "anchor batch rejected";
	}
	lua_pop(L, 2); // Callback results.
	if (accepted) {
		lua_getfield(L, 1, "completed");
		lua_pushinteger(L, lua_tointeger(L, -1) + 1);
		lua_remove(L, -2);
		lua_setfield(L, 1, "completed");
		lua_getfield(L, 1, "next_index");
		lua_pushinteger(L, lua_tointeger(L, -1) + 1);
		lua_remove(L, -2);
		lua_setfield(L, 1, "next_index");
		lua_pushnil(L);
		lua_setfield(L, 1, "active");
		lua_pushboolean(L, true);
		lua_setfield(L, 1, "persist_dirty");
		lua_pushnumber(L, now + 2);
		lua_setfield(L, 1, "next_attempt");
		lua_pop(L, 3); // Queue, minp, maxp.
		return return_status("accepted", "");
	}
	if (rejection == "anchor storage write failed") {
		lua_pushnil(L);
		lua_setfield(L, 1, "active");
		lua_pushnumber(L, now + 2);
		lua_setfield(L, 1, "next_attempt");
		lua_pop(L, 3); // Queue, minp, maxp.
		return return_status("storage_retry", rejection);
	}
	lua_pop(L, 3); // Queue, minp, maxp.
	return return_status("failed", rejection);
}

int ModApiFmMob::l_native_earth_anchor_background_restore(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const lua_Integer chunksize = luaL_checkinteger(L, 3);
	const double now = luaL_checknumber(L, 4);
	auto invalid = [L]() {
		lua_settop(L, 4);
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	};
	if (chunksize < 1 || chunksize > 64)
		return invalid();
	lua_getfield(L, 1, "version");
	const double version_value = lua_tonumber(L, -1);
	const bool version_valid = lua_type(L, -1) == LUA_TNUMBER &&
							   std::isfinite(version_value) &&
							   std::floor(version_value) == version_value &&
							   (version_value == 1 || version_value == 2);
	const lua_Integer version =
			version_valid ? static_cast<lua_Integer>(version_value) : 0;
	lua_pop(L, 1);
	if (version != 1 && version != 2)
		return invalid();
	lua_getfield(L, 1, "identity");
	const bool identity_matches = lua_equal(L, -1, 2);
	lua_pop(L, 1);
	if (!identity_matches)
		return invalid();
	lua_getfield(L, 1, "queue");
	const int queue = lua_gettop(L);
	if (!lua_istable(L, queue))
		return invalid();
	lua_pushcfunction(L, l_native_earth_anchor_dense_size);
	lua_pushvalue(L, queue);
	lua_pushinteger(L, 64);
	lua_call(L, 2, 1);
	if (!lua_isnumber(L, -1))
		return invalid();
	const int queue_size = lua_tointeger(L, -1);
	lua_pop(L, 1);
	auto counter = [L](const char *name, lua_Integer maximum, lua_Integer &value) {
		lua_getfield(L, 1, name);
		const double number = lua_tonumber(L, -1);
		const bool valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(number) &&
						   std::floor(number) == number && number >= 0 &&
						   number <= maximum;
		if (valid)
			value = static_cast<lua_Integer>(number);
		lua_pop(L, 1);
		return valid;
	};
	lua_Integer next_index = 0, completed = 0, failed = 0;
	if (!counter("next_index", queue_size + 1, next_index) || next_index < 1 ||
			!counter("completed", queue_size, completed) ||
			!counter("failed", queue_size, failed) ||
			completed + failed != next_index - 1)
		return invalid();
	int retries = 0;
	if (version == 2) {
		lua_getfield(L, 1, "retry_queue");
		retries = lua_gettop(L);
		if (!lua_istable(L, retries))
			return invalid();
		lua_pushcfunction(L, l_native_earth_anchor_dense_size);
		lua_pushvalue(L, retries);
		lua_pushinteger(L, 64);
		lua_call(L, 2, 1);
		if (!lua_isnumber(L, -1))
			return invalid();
		const int retry_count = lua_tointeger(L, -1);
		lua_pop(L, 1);
		std::unordered_set<std::string> seen;
		for (int i = 1; i <= retry_count; ++i) {
			lua_rawgeti(L, retries, i);
			const int retry = lua_gettop(L);
			if (!lua_istable(L, retry))
				return invalid();
			lua_getfield(L, retry, "position");
			const int position = lua_gettop(L);
			lua_pushcfunction(L, l_native_earth_anchor_valid_bounds);
			lua_pushvalue(L, position);
			lua_pushvalue(L, position);
			lua_call(L, 2, 1);
			const bool valid_position = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, retry, "retry_after");
			const double retry_after = lua_tonumber(L, -1);
			const bool valid_time =
					lua_type(L, -1) == LUA_TNUMBER && std::isfinite(retry_after) &&
					std::floor(retry_after) == retry_after && retry_after >= 0;
			lua_pop(L, 1);
			if (!valid_position || !valid_time)
				return invalid();
			for (const char *axis : {"x", "y", "z"}) {
				lua_pushcfunction(L, l_native_earth_anchor_chunk_axis);
				lua_getfield(L, position, axis);
				lua_pushinteger(L, chunksize);
				lua_call(L, 2, 1);
				lua_setfield(L, position, axis);
			}
			const v3opos_t p = check_v3o(L, position);
			const std::string key = std::to_string(p.X) + ":" + std::to_string(p.Y) +
									":" + std::to_string(p.Z);
			if (!seen.insert(key).second)
				return invalid();
			lua_pop(L, 2); // Position and retry.
		}
	} else {
		lua_newtable(L);
		retries = lua_gettop(L);
	}
	std::unordered_set<std::string> queued;
	for (int i = 1; i <= queue_size; ++i) {
		lua_rawgeti(L, queue, i);
		const int position = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_anchor_valid_bounds);
		lua_pushvalue(L, position);
		lua_pushvalue(L, position);
		lua_call(L, 2, 1);
		const bool valid_position = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!valid_position)
			return invalid();
		lua_getfield(L, position, "attempts");
		const bool attempts_valid =
				lua_isnil(L, -1) ||
				(lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
						std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
						lua_tonumber(L, -1) >= 0 && lua_tonumber(L, -1) < 3);
		lua_pop(L, 1);
		if (!attempts_valid)
			return invalid();
		for (const char *axis : {"x", "y", "z"}) {
			lua_pushcfunction(L, l_native_earth_anchor_chunk_axis);
			lua_getfield(L, position, axis);
			lua_pushinteger(L, chunksize);
			lua_call(L, 2, 1);
			lua_setfield(L, position, axis);
		}
		const v3opos_t p = check_v3o(L, position);
		const std::string key = std::to_string(p.X) + ":" + std::to_string(p.Y) + ":" +
								std::to_string(p.Z);
		if (!queued.insert(key).second)
			return invalid();
		lua_pop(L, 1);
	}
	if (queue_size == 0)
		lua_pushnil(L);
	else {
		lua_createtable(L, 0, 5);
		for (const char *name : {"next_index", "completed", "failed"}) {
			lua_getfield(L, 1, name);
			lua_setfield(L, -2, name);
		}
		lua_pushvalue(L, queue);
		lua_setfield(L, -2, "queue");
		lua_pushnumber(L, now + 1);
		lua_setfield(L, -2, "next_attempt");
	}
	lua_pushvalue(L, retries);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_background_finish(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);	 // Batch.
	luaL_checktype(L, 2, LUA_TTABLE);	 // Deferred retries.
	luaL_checktype(L, 3, LUA_TFUNCTION); // Save callback.
	luaL_checktype(L, 4, LUA_TFUNCTION); // Clear callback.
	lua_getfield(L, 1, "queue");
	const int queue = lua_gettop(L);
	lua_getfield(L, 1, "next_index");
	const lua_Integer next_index = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	const int queue_size = lua_objlen(L, queue);
	if (next_index <= queue_size) {
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		return 2;
	}
	lua_newtable(L);
	lua_setfield(L, 1, "queue");
	lua_pushinteger(L, 1);
	lua_setfield(L, 1, "next_index");
	lua_pushinteger(L, 0);
	lua_setfield(L, 1, "completed");
	lua_pushinteger(L, 0);
	lua_setfield(L, 1, "failed");
	if (lua_objlen(L, 2) == 0) {
		lua_pushvalue(L, 4);
		lua_call(L, 0, 1);
		const bool cleared = lua_toboolean(L, -1);
		lua_pushboolean(L, true);
		lua_pushboolean(L, cleared);
		return 2;
	}
	lua_pushboolean(L, true);
	lua_setfield(L, 1, "persist_dirty");
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	const bool saved = lua_toboolean(L, -1);
	if (saved) {
		lua_pushboolean(L, false);
		lua_setfield(L, 1, "persist_dirty");
	}
	lua_pushboolean(L, true);
	lua_pushboolean(L, saved);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_background_skip_cached(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);	 // Batch.
	luaL_checktype(L, 2, LUA_TFUNCTION); // Cache lookup.
	lua_getfield(L, 1, "queue");
	const int queue = lua_gettop(L);
	lua_getfield(L, 1, "next_index");
	lua_Integer index = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	const int queue_size = lua_objlen(L, queue);
	int skipped = 0;
	while (index <= queue_size) {
		lua_rawgeti(L, queue, index);
		const v3opos_t position = check_v3o(L, -1);
		const std::string key = std::to_string(position.X) + ":" +
								std::to_string(position.Y) + ":" +
								std::to_string(position.Z);
		lua_pop(L, 1);
		lua_pushvalue(L, 2);
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 1);
		const bool cached = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!cached)
			break;
		++index;
		++skipped;
	}
	if (skipped > 0) {
		lua_pushinteger(L, index);
		lua_setfield(L, 1, "next_index");
		lua_getfield(L, 1, "completed");
		lua_pushinteger(L, lua_tointeger(L, -1) + skipped);
		lua_remove(L, -2);
		lua_setfield(L, 1, "completed");
		lua_pushboolean(L, true);
		lua_setfield(L, 1, "persist_dirty");
	}
	lua_pushinteger(L, skipped);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_background_request(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Batch.
	const double now = luaL_checknumber(L, 2);
	lua_getfield(L, 1, "queue");
	const int queue = lua_gettop(L);
	lua_getfield(L, 1, "next_index");
	const lua_Integer index = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	lua_rawgeti(L, queue, index);
	const int position = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, position);
	const int called = lua_pcall(L, 1, 1, 0);
	if (called == 0 && lua_type(L, -1) == LUA_TNUMBER) {
		const lua_Number id = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_createtable(L, 0, 2);
		lua_pushnumber(L, id);
		lua_setfield(L, -2, "id");
		lua_pushnumber(L, now);
		lua_setfield(L, -2, "started");
		lua_setfield(L, 1, "active");
		lua_pop(L, 2); // Position and queue.
		lua_pushliteral(L, "started");
		lua_pushnil(L);
		return 2;
	}
	std::string detail;
	if (called != 0) {
		size_t length = 0;
		const char *message = lua_tolstring(L, -1, &length);
		if (message)
			detail.assign(message, length);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1); // Non-numeric worker request id.
	}
	lua_pushnumber(L, now + 2);
	lua_setfield(L, 1, "next_attempt");
	lua_pop(L, 2); // Position and queue.
	lua_pushstring(L, called == 0 ? "retry" : "error");
	if (detail.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, detail.data(), detail.size());
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_background_timeout(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Batch.
	const double now = luaL_checknumber(L, 2);
	const double timeout = luaL_checknumber(L, 3);
	lua_getfield(L, 1, "active");
	const int active = lua_gettop(L);
	if (!lua_istable(L, active)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, active, "started");
	const double started = lua_tonumber(L, -1);
	const bool expired = lua_type(L, -1) == LUA_TNUMBER && now - started > timeout;
	lua_pop(L, 1);
	if (expired && lua_isfunction(L, 4)) {
		lua_getfield(L, active, "id");
		lua_pushvalue(L, 4);
		lua_insert(L, -2);
		if (lua_pcall(L, 1, 0, 0) != 0)
			lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushboolean(L, expired);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_background_poll(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Batch.
	lua_getfield(L, 1, "active");
	const int active = lua_gettop(L);
	if (!lua_istable(L, active)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		lua_pushnil(L);
		return 2;
	}
	lua_getfield(L, active, "id");
	const int id = lua_gettop(L);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, id);
	const int called = lua_pcall(L, 1, 1, 0);
	lua_remove(L, id);
	lua_remove(L, active);
	lua_pushboolean(L, called == 0);
	lua_insert(L, -2);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_chunk_axis(lua_State *L)
{
	const double value = luaL_checknumber(L, 1), chunksize = luaL_checknumber(L, 2);
	const double block = std::floor(value / 16);
	const double offset = -std::floor(chunksize / 2);
	lua_pushnumber(
			L, (std::floor((block - offset) / chunksize) * chunksize + offset) * 16);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_chunk_min(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checknumber(L, 2);
	lua_createtable(L, 0, 3);
	const int result = lua_gettop(L);
	for (const char *axis : {"x", "y", "z"}) {
		lua_pushcfunction(L, l_native_earth_anchor_chunk_axis);
		lua_getfield(L, 1, axis);
		lua_pushvalue(L, 2);
		lua_call(L, 2, 1);
		lua_setfield(L, result, axis);
	}
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_valid_bounds(lua_State *L)
{
	bool valid = lua_istable(L, 1) && lua_istable(L, 2);
	if (valid) {
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, 1, axis);
			lua_getfield(L, 2, axis);
			const double low = lua_tonumber(L, -2), high = lua_tonumber(L, -1);
			valid = lua_type(L, -2) == LUA_TNUMBER && lua_type(L, -1) == LUA_TNUMBER &&
					std::isfinite(low) && std::isfinite(high) && std::floor(low) == low &&
					std::floor(high) == high && low >= -2147483648.0 &&
					high <= 2147483647.0 && low <= high;
			lua_pop(L, 2);
			if (!valid)
				break;
		}
	}
	lua_pushboolean(L, valid);
	return 1;
}
