// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <array>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace
{
enum CacheOperation
{
	CACHE_CLEAR_BATCH = 1,
	CACHE_PERSIST_INDEX,
	CACHE_REMOVE_PERSISTENT,
	CACHE_ADD_BATCH,
	CACHE_SAVE_BATCH,
	CACHE_LOAD_BATCH,
	CACHE_NEARBY_BATCHES,
	CACHE_CHUNK_CACHED,
	CACHE_ACCEPT_BATCH,
	CACHE_SAVE_REBUILD,
	CACHE_CLEAR_REBUILD,
};

void pushContextField(lua_State *L, const char *name)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

void setContextField(lua_State *L, const char *name, int value)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, value);
	lua_setfield(L, -2, name);
	lua_pop(L, 1);
}

void pushCacheClosure(lua_State *L, int context, CacheOperation operation)
{
	lua_pushvalue(L, context);
	lua_pushinteger(L, operation);
	lua_pushcclosure(L, ModApiFmMob::l_native_earth_anchor_cache_dispatch, 2);
}

void pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
}

bool callCore(lua_State *L, const char *name, int arguments, int results)
{
	pushCoreFunction(L, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, -(arguments + 1));
	lua_call(L, arguments, results);
	return true;
}
} // namespace

int ModApiFmMob::l_native_earth_anchor_cache_dispatch(lua_State *L)
{
	const int base = lua_gettop(L);
	const auto operation =
			static_cast<CacheOperation>(lua_tointeger(L, lua_upvalueindex(2)));
	auto pushArg = [L](int index) { lua_pushvalue(L, index); };
	auto pushField = [L](const char *name) { pushContextField(L, name); };
	int arguments = 0;
	int results = 0;
	bool update_entries = false;
	const char *native = nullptr;
	switch (operation) {
	case CACHE_CLEAR_BATCH:
		native = "native_earth_anchor_clear_batch";
		pushArg(1);
		pushField("batches");
		pushField("order");
		pushField("source_counts");
		arguments = 4;
		break;
	case CACHE_PERSIST_INDEX:
		native = "native_earth_anchor_persist_index";
		if (lua_istable(L, 1))
			pushArg(1);
		else
			pushField("persistent_entries");
		pushField("identity");
		pushField("index_key");
		pushField("write_storage");
		arguments = 4;
		results = 1;
		break;
	case CACHE_REMOVE_PERSISTENT:
		native = "native_earth_anchor_remove_persistent";
		pushArg(1);
		pushField("persistent_entries");
		pushField("persist_index");
		pushField("clear_storage");
		arguments = 4;
		results = 2;
		update_entries = true;
		break;
	case CACHE_ADD_BATCH:
		native = "native_earth_anchor_add_batch";
		pushArg(1);
		pushArg(2);
		pushField("batches");
		pushField("order");
		pushField("source_counts");
		pushField("memory_limit");
		arguments = 6;
		break;
	case CACHE_SAVE_BATCH:
		native = "native_earth_anchor_save_batch";
		for (int i = 1; i <= 4; ++i)
			pushArg(i);
		pushField("persistent_entries");
		pushField("cache_limit");
		pushField("write_storage");
		pushField("persist_index");
		pushField("clear_storage");
		pushField("identity");
		arguments = 10;
		results = 2;
		update_entries = true;
		break;
	case CACHE_LOAD_BATCH:
		native = "native_earth_anchor_load_batch";
		pushArg(1);
		pushField("storage");
		pushField("identity");
		pushField("validate_batch");
		pushField("add_cached_batch");
		arguments = 5;
		results = 1;
		break;
	case CACHE_NEARBY_BATCHES:
		native = "native_earth_anchor_nearby_batches";
		for (int i = 1; i <= 5; ++i)
			pushArg(i);
		pushField("persistent_entries");
		pushField("batches");
		pushField("load_persistent_batch");
		pushField("remove_persistent");
		pushField("population_radius");
		pushField("route_graph_radius");
		arguments = 11;
		break;
	case CACHE_CHUNK_CACHED:
		native = "native_earth_anchor_chunk_cached";
		pushArg(1);
		pushField("batches");
		pushField("persistent_entries");
		pushField("load_persistent_batch");
		pushField("remove_persistent");
		arguments = 5;
		results = 1;
		break;
	case CACHE_ACCEPT_BATCH:
		native = "native_earth_anchor_accept_batch";
		for (int i = 1; i <= 4; ++i)
			pushArg(i);
		pushField("validate_batch");
		pushField("save_persistent_batch");
		pushField("clear_batch");
		pushField("add_cached_batch");
		arguments = 8;
		results = 2;
		break;
	case CACHE_SAVE_REBUILD:
		native = "native_earth_anchor_save_rebuild";
		pushArg(1);
		pushField("identity");
		pushField("state");
		pushField("storage");
		arguments = 4;
		results = 1;
		break;
	case CACHE_CLEAR_REBUILD:
		native = "native_earth_anchor_clear_rebuild";
		pushField("storage");
		arguments = 1;
		results = 1;
		break;
	}
	if (!native || !callCore(L, native, arguments, results))
		return luaL_error(L, "native Earth anchor cache operation is unavailable");
	if (update_entries && lua_istable(L, base + 2))
		setContextField(L, "persistent_entries", base + 2);
	if (update_entries) {
		const bool ok = lua_toboolean(L, base + 1) != 0;
		lua_settop(L, base);
		lua_pushboolean(L, ok);
		return 1;
	}
	return results;
}

int ModApiFmMob::l_native_earth_anchor_cache_admin_active(lua_State *L)
{
	lua_getfield(L, lua_upvalueindex(1), "batch");
	lua_pushboolean(L, !lua_isnil(L, -1));
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_cache_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checkstack(L, 48, "Earth anchor cache context stack");
	lua_newtable(L);
	const int context = lua_gettop(L);
	for (const char *name : {"CACHE_INDEX_KEY", "CACHE_LIMIT",
				 "EAGER_CACHE_RESTORE_LIMIT", "MEMORY_CACHE_LIMIT", "POPULATION_RADIUS",
				 "ROUTE_GRAPH_RADIUS", "cache_identity", "storage", "validate_batch",
				 "admin_rebuild_state", "BACKGROUND_REBUILD_INTERVAL"}) {
		lua_getfield(L, 1, name);
		lua_setfield(L, context, name);
	}
	for (const char *name : {"CACHE_INDEX_KEY", "CACHE_LIMIT",
				 "EAGER_CACHE_RESTORE_LIMIT", "MEMORY_CACHE_LIMIT", "POPULATION_RADIUS",
				 "ROUTE_GRAPH_RADIUS", "cache_identity", "storage", "validate_batch",
				 "admin_rebuild_state", "BACKGROUND_REBUILD_INTERVAL"}) {
		const char *target = name;
		if (std::string_view(name) == "CACHE_INDEX_KEY")
			target = "index_key";
		if (std::string_view(name) == "CACHE_LIMIT")
			target = "cache_limit";
		if (std::string_view(name) == "MEMORY_CACHE_LIMIT")
			target = "memory_limit";
		if (std::string_view(name) == "POPULATION_RADIUS")
			target = "population_radius";
		if (std::string_view(name) == "ROUTE_GRAPH_RADIUS")
			target = "route_graph_radius";
		lua_getfield(L, context, name);
		lua_setfield(L, context, target);
	}
	lua_getfield(L, context, "admin_rebuild_state");
	lua_pushcclosure(L, l_native_earth_anchor_cache_admin_active, 1);
	lua_setfield(L, context, "admin_rebuild_active");
	lua_pushcfunction(L, l_native_earth_anchor_storage_writer);
	lua_getfield(L, context, "storage");
	lua_call(L, 1, 1);
	lua_setfield(L, context, "write_storage");
	lua_pushcfunction(L, l_native_earth_anchor_storage_delete_api);
	lua_getfield(L, context, "storage");
	lua_getfield(L, context, "index_key");
	lua_getfield(L, context, "cache_limit");
	const lua_Integer cleanup_limit = luaL_checkinteger(L, -1) + 128;
	lua_pop(L, 1);
	lua_pushinteger(L, cleanup_limit);
	lua_call(L, 3, 1);
	const int deletes = lua_gettop(L);
	lua_getfield(L, deletes, "clear");
	lua_setfield(L, context, "clear_storage");
	lua_getfield(L, deletes, "retry");
	lua_setfield(L, context, "retry_storage_deletes");
	lua_getfield(L, deletes, "valid");
	const bool deletes_valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	if (!deletes_valid) {
		pushCoreFunction(L, "log");
		lua_pushliteral(L, "error");
		lua_pushliteral(L, "[freeminer_earth_mobs] invalid storage cleanup queue");
		lua_call(L, 2, 0);
	}
	for (const char *name : {"batches", "order", "source_counts", "persistent_entries"}) {
		lua_newtable(L);
		lua_setfield(L, context, name);
	}
	lua_newtable(L);
	lua_pushboolean(L, 0);
	lua_setfield(L, -2, "background_rebuild_restore_checked");
	lua_pushboolean(L, 0);
	lua_setfield(L, -2, "background_rebuild_restore_failed");
	lua_newtable(L);
	lua_setfield(L, -2, "background_rebuild_retry_queue");
	lua_setfield(L, context, "state");

	const std::array<std::pair<const char *, CacheOperation>, 11> closures = {
			{{"clear_batch", CACHE_CLEAR_BATCH}, {"persist_index", CACHE_PERSIST_INDEX},
					{"remove_persistent", CACHE_REMOVE_PERSISTENT},
					{"add_cached_batch", CACHE_ADD_BATCH},
					{"save_persistent_batch", CACHE_SAVE_BATCH},
					{"load_persistent_batch", CACHE_LOAD_BATCH},
					{"nearby_persistent_batches", CACHE_NEARBY_BATCHES},
					{"anchor_chunk_is_cached", CACHE_CHUNK_CACHED},
					{"accept_anchor_batch", CACHE_ACCEPT_BATCH},
					{"save_background_rebuild_state", CACHE_SAVE_REBUILD},
					{"clear_background_rebuild_state", CACHE_CLEAR_REBUILD}}};
	for (const auto &closure : closures) {
		pushCacheClosure(L, context, closure.second);
		lua_setfield(L, context, closure.first);
	}
	lua_pushcfunction(L, l_native_earth_anchor_load_index);
	lua_getfield(L, context, "storage");
	lua_getfield(L, context, "index_key");
	lua_getfield(L, context, "cache_identity");
	lua_getfield(L, context, "cache_limit");
	lua_getfield(L, context, "EAGER_CACHE_RESTORE_LIMIT");
	lua_getfield(L, context, "clear_storage");
	lua_getfield(L, context, "load_persistent_batch");
	lua_getfield(L, context, "persist_index");
	lua_call(L, 8, 1);
	lua_setfield(L, context, "persistent_entries");

	lua_pushcfunction(L, l_native_earth_anchor_chunk_query_factory);
	lua_getfield(L, context, "batches");
	lua_getfield(L, context, "source_counts");
	lua_call(L, 2, 1);
	lua_setfield(L, context, "get_chunk_anchors");
	lua_getglobal(L, "freeminer_earth_mobs");
	if (lua_istable(L, -1)) {
		lua_getfield(L, context, "get_chunk_anchors");
		lua_setfield(L, -2, "get_chunk_anchors");
	}
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_earth_anchor_generated_register);
	lua_getfield(L, context, "accept_anchor_batch");
	lua_call(L, 1, 0);
	lua_pushcfunction(L, l_native_earth_anchor_background_register_enqueue);
	lua_getfield(L, context, "state");
	lua_getfield(L, context, "admin_rebuild_active");
	lua_getfield(L, context, "anchor_chunk_is_cached");
	lua_getfield(L, context, "save_background_rebuild_state");
	lua_getfield(L, context, "BACKGROUND_REBUILD_INTERVAL");
	lua_pushinteger(L, 10);
	lua_call(L, 6, 1);
	if (!lua_toboolean(L, -1))
		return luaL_error(L, "could not register Earth background anchor enqueue step");
	lua_pop(L, 1);

	lua_newtable(L);
	const int result = lua_gettop(L);
	for (const char *name : {"batches", "source_counts", "state", "write_storage",
				 "clear_storage", "retry_storage_deletes", "nearby_persistent_batches",
				 "accept_anchor_batch", "admin_rebuild_active", "anchor_chunk_is_cached",
				 "save_background_rebuild_state", "clear_background_rebuild_state",
				 "get_chunk_anchors"}) {
		lua_getfield(L, context, name);
		lua_setfield(L, result, name);
	}
	for (const char *name :
			{"chunk_key", "containing_mapgen_chunk_min", "valid_bounds"}) {
		const char *native = name == std::string_view("chunk_key")
									 ? "native_earth_anchor_chunk_key"
							 : name == std::string_view("valid_bounds")
									 ? "native_earth_anchor_valid_bounds"
									 : "native_earth_anchor_chunk_min";
		pushCoreFunction(L, native);
		lua_setfield(L, result, name);
	}
	return 1;
}
