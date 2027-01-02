// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_anchor_persistence_common.h"

int ModApiFmMob::l_native_earth_anchor_cache_identity(lua_State *L)
{
	struct Input
	{
		const char *label;
		const char *name;
		bool mapgen;
	};
	static constexpr std::array<Input, 21> inputs = {{{"source", nullptr, false},
			{"earth", "mg_earth", true}, {"chunksize", "chunksize", true},
			{"seed", "seed", true}, {"scale", "arnis.scale", false},
			{"height_multiplier", "arnis.height_multiplier", false},
			{"latitude", "arnis.celestial_latitude_degrees", false},
			{"ground_level", "arnis.ground_level", false},
			{"rotation", "arnis.rotation", false}, {"min_y", "arnis.min_y", false},
			{"max_y", "arnis.max_y", false}, {"path", "arnis.path", false},
			{"file", "arnis.file", false}, {"world_name", "arnis.world_name", false},
			{"mode", "arnis.mode", false}, {"projection", "arnis.projection", false},
			{"road_detail", "arnis.road_detail", false},
			{"terrain", "arnis.terrain", false}, {"body", "arnis.body", false},
			{"vanilla_height", "arnis.vanilla_height", false},
			{"use_3d", "arnis.use_3d", false}}};
	if (lua_gettop(L) != 3)
		return luaL_error(L, "expected source revision, settings, and mapgen getter");
	if (lua_type(L, 2) != LUA_TTABLE && lua_type(L, 2) != LUA_TUSERDATA)
		return luaL_argerror(L, 2, "expected settings object");
	luaL_checktype(L, 3, LUA_TFUNCTION);
	std::string identity = "earth-anchor-cache-v9";
	for (size_t i = 0; i < inputs.size(); ++i) {
		if (i == 0) {
			lua_pushvalue(L, 1);
		} else if (inputs[i].mapgen) {
			lua_pushvalue(L, 3);
			lua_pushstring(L, inputs[i].name);
			lua_call(L, 1, 1);
		} else {
			lua_getfield(L, 2, "get");
			if (!lua_isfunction(L, -1))
				return luaL_error(L, "core.settings:get is unavailable");
			lua_pushvalue(L, 2);
			lua_pushstring(L, inputs[i].name);
			lua_call(L, 2, 1);
		}
		size_t length = 0;
		const char *value = lua_isnil(L, -1) ? "" : luaL_checklstring(L, -1, &length);
		identity.push_back('\n');
		identity.append(inputs[i].label);
		identity.push_back('=');
		identity += fingerprint(std::string_view(value, length));
		lua_pop(L, 1);
	}
	lua_pushlstring(L, identity.data(), identity.size());
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_load_batch(lua_State *L)
{
	luaL_checkstack(L, 24, "anchor batch load stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 5, LUA_TFUNCTION);
	lua_getfield(L, 1, "key");
	const int key = lua_gettop(L);
	lua_getfield(L, 2, "get_string");
	lua_pushvalue(L, 2);
	lua_pushliteral(L, "anchor_cache:batch:");
	lua_pushvalue(L, key);
	lua_concat(L, 2);
	lua_call(L, 2, 1);
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0)
		return answer(L, false);
	const int raw = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	lua_pushvalue(L, raw);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		return answer(L, false);
	const int saved = lua_gettop(L);
	lua_getfield(L, saved, "version");
	const bool version = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
	lua_pop(L, 1);
	lua_getfield(L, saved, "identity");
	const bool identity = lua_equal(L, -1, 3);
	lua_pop(L, 1);
	lua_getfield(L, saved, "minp");
	const int minp = lua_gettop(L);
	lua_getfield(L, saved, "maxp");
	const int maxp = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_anchor_valid_bounds);
	lua_pushvalue(L, minp);
	lua_pushvalue(L, maxp);
	lua_call(L, 2, 1);
	const bool bounds = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!version || !identity || !bounds)
		return answer(L, false);
	lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
	lua_pushvalue(L, minp);
	lua_call(L, 1, 1);
	const bool same_key = lua_equal(L, -1, key);
	lua_pop(L, 1);
	if (!same_key)
		return answer(L, false);
	for (const char *name : {"minp", "maxp"}) {
		const int actual = name[1] == 'i' ? minp : maxp;
		lua_getfield(L, 1, name);
		const int expected = lua_gettop(L);
		if (!lua_istable(L, expected))
			return answer(L, false);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, actual, axis);
			lua_getfield(L, expected, axis);
			const bool equal = lua_equal(L, -1, -2);
			lua_pop(L, 2);
			if (!equal)
				return answer(L, false);
		}
		lua_pop(L, 1);
	}
	lua_pushvalue(L, 4);
	lua_createtable(L, 0, 2);
	lua_pushinteger(L, 5);
	lua_setfield(L, -2, "version");
	lua_getfield(L, saved, "anchors");
	lua_setfield(L, -2, "anchors");
	lua_pushvalue(L, minp);
	lua_pushvalue(L, maxp);
	lua_call(L, 3, 1);
	if (!lua_toboolean(L, -1))
		return answer(L, false);
	const int anchors = lua_gettop(L);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, key);
	lua_pushvalue(L, anchors);
	lua_call(L, 2, 0);
	return answer(L, true);
}

int ModApiFmMob::l_native_earth_anchor_persist_index(lua_State *L)
{
	luaL_checktype(L, 4, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	lua_createtable(L, 0, 3);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "version");
	lua_pushvalue(L, 2);
	lua_setfield(L, -2, "identity");
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "entries");
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return answer(L, false);
	const int serialized = lua_gettop(L);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, serialized);
	lua_call(L, 2, 1);
	return answer(L, lua_toboolean(L, -1));
}

int ModApiFmMob::l_native_earth_anchor_remove_persistent(lua_State *L)
{
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	lua_newtable(L);
	const int entries = lua_gettop(L);
	int output = 0;
	bool found = false;
	for (int i = 1, count = lua_objlen(L, 2); i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		lua_getfield(L, -1, "key");
		const bool match = lua_equal(L, -1, 1);
		lua_pop(L, 1);
		if (match) {
			found = true;
			lua_pop(L, 1);
		} else {
			lua_rawseti(L, entries, ++output);
		}
	}
	if (!found)
		return answer(L, true);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, entries);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return answer(L, false);
	lua_pop(L, 1);
	lua_pushvalue(L, 4);
	lua_pushliteral(L, "anchor_cache:batch:");
	lua_pushvalue(L, 1);
	lua_concat(L, 2);
	lua_call(L, 1, 0);
	lua_pushboolean(L, true);
	lua_pushvalue(L, entries);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_save_batch(lua_State *L)
{
	luaL_checkstack(L, 32, "anchor batch save stack");
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	const lua_Integer limit = luaL_checkinteger(L, 6);
	if (limit < 1)
		return answer(L, false);
	for (int i = 7; i <= 9; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	lua_createtable(L, 0, 3);
	const int entry = lua_gettop(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, entry, "key");
	for (int i = 2; i <= 3; ++i) {
		lua_createtable(L, 0, 3);
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, i, axis);
			lua_setfield(L, -2, axis);
		}
		lua_setfield(L, entry, i == 2 ? "minp" : "maxp");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	lua_createtable(L, 0, 5);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "version");
	lua_pushvalue(L, 10);
	lua_setfield(L, -2, "identity");
	lua_getfield(L, entry, "minp");
	lua_setfield(L, -2, "minp");
	lua_getfield(L, entry, "maxp");
	lua_setfield(L, -2, "maxp");
	lua_pushvalue(L, 4);
	lua_setfield(L, -2, "anchors");
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return answer(L, false);
	const int serialized = lua_gettop(L);
	lua_pushvalue(L, 7);
	lua_pushliteral(L, "anchor_cache:batch:");
	lua_pushvalue(L, 1);
	lua_concat(L, 2);
	lua_pushvalue(L, serialized);
	lua_call(L, 2, 1);
	if (!lua_toboolean(L, -1))
		return answer(L, false);
	lua_pop(L, 1);
	lua_newtable(L);
	const int entries = lua_gettop(L);
	int count = 0;
	for (int i = 1, n = lua_objlen(L, 5); i <= n; ++i) {
		lua_rawgeti(L, 5, i);
		lua_getfield(L, -1, "key");
		const bool same = lua_equal(L, -1, 1);
		lua_pop(L, 1);
		if (same)
			lua_pop(L, 1);
		else
			lua_rawseti(L, entries, ++count);
	}
	lua_pushvalue(L, entry);
	lua_rawseti(L, entries, ++count);
	lua_newtable(L);
	const int evicted = lua_gettop(L);
	const int remove_count = count > limit ? count - limit : 0;
	for (int i = 1; i <= remove_count; ++i) {
		lua_rawgeti(L, entries, i);
		lua_getfield(L, -1, "key");
		lua_rawseti(L, evicted, i);
		lua_pop(L, 1);
	}
	if (remove_count) {
		for (int i = remove_count + 1; i <= count; ++i) {
			lua_rawgeti(L, entries, i);
			lua_rawseti(L, entries, i - remove_count);
		}
		for (int i = count - remove_count + 1; i <= count; ++i) {
			lua_pushnil(L);
			lua_rawseti(L, entries, i);
		}
	}
	lua_pushvalue(L, 8);
	lua_pushvalue(L, entries);
	lua_call(L, 1, 1);
	if (!lua_toboolean(L, -1))
		return answer(L, false);
	lua_pop(L, 1);
	for (int i = 1; i <= remove_count; ++i) {
		lua_pushvalue(L, 9);
		lua_pushliteral(L, "anchor_cache:batch:");
		lua_rawgeti(L, evicted, i);
		lua_concat(L, 2);
		lua_call(L, 1, 0);
	}
	lua_pushboolean(L, true);
	lua_pushvalue(L, entries);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_load_index(lua_State *L)
{
	luaL_checkstack(L, 32, "anchor index restoration stack");
	const int limit = luaL_checkinteger(L, 4), eager = luaL_checkinteger(L, 5);
	for (int i = 6; i <= 8; ++i)
		luaL_checktype(L, i, LUA_TFUNCTION);
	lua_newtable(L);
	const int result = lua_gettop(L);
	auto clear_index = [&]() {
		lua_pushvalue(L, 6);
		lua_pushvalue(L, 2);
		lua_call(L, 1, 0);
	};
	auto clear_batch = [&](int key) {
		lua_pushvalue(L, 6);
		lua_pushliteral(L, "anchor_cache:batch:");
		lua_pushvalue(L, key);
		lua_concat(L, 2);
		lua_call(L, 1, 0);
	};
	lua_getfield(L, 1, "get_string");
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_call(L, 2, 1);
	if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0) {
		lua_pushvalue(L, result);
		return 1;
	}
	const int raw = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	lua_pushvalue(L, raw);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1)) {
		clear_index();
		lua_pushvalue(L, result);
		return 1;
	}
	const int saved = lua_gettop(L);
	lua_getfield(L, saved, "version");
	const bool version = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
	lua_pop(L, 1);
	lua_getfield(L, saved, "entries");
	const int entries = lua_gettop(L);
	if (!version || !lua_istable(L, entries) || lua_objlen(L, entries) > limit) {
		clear_index();
		lua_pushvalue(L, result);
		return 1;
	}
	lua_getfield(L, saved, "identity");
	const bool identity = lua_equal(L, -1, 3);
	lua_pop(L, 1);
	const int count = lua_objlen(L, entries);
	if (!identity) {
		for (int i = 1; i <= count; ++i) {
			lua_rawgeti(L, entries, i);
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "key");
				if (lua_type(L, -1) == LUA_TSTRING) {
					size_t length;
					const char *key = lua_tolstring(L, -1, &length);
					size_t p = 0;
					bool valid = true;
					for (int axis = 0; axis < 3 && valid; ++axis) {
						if (p < length && key[p] == '-')
							++p;
						const size_t start = p;
						while (p < length && key[p] >= '0' && key[p] <= '9')
							++p;
						valid = p > start &&
								(axis == 2 ? p == length : p < length && key[p++] == ':');
					}
					if (valid)
						clear_batch(lua_gettop(L));
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		clear_index();
		lua_pushvalue(L, result);
		return 1;
	}
	lua_newtable(L);
	const int seen = lua_gettop(L);
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, entries, i);
		const int entry = lua_gettop(L);
		if (!lua_istable(L, entry)) {
			clear_index();
			lua_newtable(L);
			return 1;
		}
		lua_getfield(L, entry, "key");
		const int key = lua_gettop(L);
		lua_getfield(L, entry, "minp");
		const int minp = lua_gettop(L);
		lua_getfield(L, entry, "maxp");
		const int maxp = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_anchor_valid_bounds);
		lua_pushvalue(L, minp);
		lua_pushvalue(L, maxp);
		lua_call(L, 2, 1);
		const bool valid_bounds = lua_toboolean(L, -1);
		lua_pop(L, 1);
		bool valid = lua_type(L, key) == LUA_TSTRING && valid_bounds;
		if (valid) {
			lua_pushcfunction(L, l_native_earth_anchor_chunk_key);
			lua_pushvalue(L, minp);
			lua_call(L, 1, 1);
			valid = lua_equal(L, -1, key);
			lua_pop(L, 1);
			lua_pushvalue(L, key);
			lua_gettable(L, seen);
			valid = valid && !lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		if (!valid) {
			clear_index();
			lua_newtable(L);
			return 1;
		}
		lua_pushvalue(L, key);
		lua_pushboolean(L, true);
		lua_settable(L, seen);
		lua_createtable(L, 0, 3);
		const int copy = lua_gettop(L);
		lua_pushvalue(L, key);
		lua_setfield(L, copy, "key");
		for (int bound : {minp, maxp}) {
			lua_createtable(L, 0, 3);
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, bound, axis);
				lua_setfield(L, -2, axis);
			}
			lua_setfield(L, copy, bound == minp ? "minp" : "maxp");
		}
		lua_rawseti(L, result, i);
		lua_pop(L, 4);
	}
	lua_newtable(L);
	const int valid_entries = lua_gettop(L);
	const int first = std::max(1, count - eager + 1);
	int output = 0;
	for (int i = 1; i <= count; ++i) {
		lua_rawgeti(L, result, i);
		const int entry = lua_gettop(L);
		bool keep = i < first;
		if (!keep) {
			lua_pushvalue(L, 7);
			lua_pushvalue(L, entry);
			lua_call(L, 1, 1);
			keep = lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		if (keep) {
			lua_rawseti(L, valid_entries, ++output);
		} else {
			lua_getfield(L, entry, "key");
			clear_batch(lua_gettop(L));
			lua_pop(L, 2);
		}
	}
	if (output != count) {
		lua_pushvalue(L, 8);
		lua_pushvalue(L, valid_entries);
		lua_call(L, 1, 0);
	}
	lua_pushvalue(L, valid_entries);
	return 1;
}
