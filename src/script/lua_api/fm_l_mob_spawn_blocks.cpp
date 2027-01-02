// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"
#include "lua_api/fm_mob_spawn_scheduler_context.h"
#include "lua_api/fm_l_mob_spawn_cooldowns.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "server/fm_mob_limits.h"
#include "mapblock.h"
#include "serverenvironment.h"

namespace
{
constexpr const char *FM_MOB_SPAWN_BLOCK_CONTEXT_METATABLE =
		"freeminer.mob_spawn_block_context";
constexpr const char *FM_MOB_RECENT_SPAWN_CONTEXT_METATABLE =
		"freeminer.mob_recent_spawn_context";

struct FmMobRecentSpawnContext
{
	using Entry = std::pair<lua_Integer, std::string>;
	std::size_t capacity = 4096;
	std::set<Entry> ordered;
	std::unordered_map<std::string, std::set<Entry>::iterator> entries;
};

struct FmMobSpawnBlockContext
{
	struct Offset
	{
		std::int32_t x;
		std::int32_t y;
		std::int32_t z;
	};
	struct PlayerPosition
	{
		double x;
		double y;
		double z;
	};
	struct Block
	{
		std::int32_t x;
		std::int32_t y;
		std::int32_t z;
		bool operator==(const Block &other) const
		{
			return x == other.x && y == other.y && z == other.z;
		}
	};
	struct BlockHash
	{
		std::size_t operator()(const Block &block) const
		{
			std::size_t result = std::hash<std::int32_t>{}(block.x);
			result ^= std::hash<std::int32_t>{}(block.y) + 0x9e3779b9 + (result << 6) +
					  (result >> 2);
			result ^= std::hash<std::int32_t>{}(block.z) + 0x9e3779b9 + (result << 6) +
					  (result >> 2);
			return result;
		}
	};
	std::vector<Offset> offsets;
	std::vector<PlayerPosition> players;
	std::vector<Block> region_blocks;
	std::unordered_set<Block, BlockHash> region_block_keys;
	std::unordered_set<std::string> seen_spawn_keys;
	lua_Integer seen_spawn_cycle = 0;
	bool has_seen_spawn_cycle = false;
	std::size_t offset_cursor = 0;
	std::size_t player_cursor = 0;
	std::size_t scan_progress = 0;
	std::size_t region_cursor = 0;
	std::size_t region_scan_checks = 0;
	std::size_t region_scan_limit = 0;
	double region_margin_squared = 0.0;
	int block_size = 0;
};

FmMobSpawnBlockContext *testContext(lua_State *L, int index)
{
	if (!lua_isuserdata(L, index) || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, FM_MOB_SPAWN_BLOCK_CONTEXT_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches ? static_cast<FmMobSpawnBlockContext *>(lua_touserdata(L, index))
				   : nullptr;
}

FmMobRecentSpawnContext *testRecentContext(lua_State *L, int index)
{
	if (!lua_isuserdata(L, index) || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, FM_MOB_RECENT_SPAWN_CONTEXT_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches ? static_cast<FmMobRecentSpawnContext *>(lua_touserdata(L, index))
				   : nullptr;
}

int gcContext(lua_State *L)
{
	auto *context = static_cast<FmMobSpawnBlockContext *>(lua_touserdata(L, 1));
	if (context)
		context->~FmMobSpawnBlockContext();
	return 0;
}

int gcRecentContext(lua_State *L)
{
	auto *context = static_cast<FmMobRecentSpawnContext *>(lua_touserdata(L, 1));
	if (context)
		context->~FmMobRecentSpawnContext();
	return 0;
}

void rememberRecent(
		FmMobRecentSpawnContext &context, const std::string &key, lua_Integer expires)
{
	const auto existing = context.entries.find(key);
	if (existing != context.entries.end()) {
		context.ordered.erase(existing->second);
		context.entries.erase(existing);
	}
	while (context.entries.size() >= context.capacity && !context.ordered.empty()) {
		const auto oldest = context.ordered.begin();
		context.entries.erase(oldest->second);
		context.ordered.erase(oldest);
	}
	const auto inserted = context.ordered.emplace(expires, key).first;
	context.entries.emplace(key, inserted);
}

std::size_t pruneRecent(FmMobRecentSpawnContext &context, lua_Integer cycle)
{
	while (!context.ordered.empty() && context.ordered.begin()->first < cycle) {
		const auto expired = context.ordered.begin();
		context.entries.erase(expired->second);
		context.ordered.erase(expired);
	}
	return context.entries.size();
}

bool refreshPlayers(lua_State *L, int index, FmMobSpawnBlockContext &context)
{
	if (!lua_istable(L, index))
		return false;
	const std::size_t count = lua_objlen(L, index);
	context.players.clear();
	context.players.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, index, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			context.players.clear();
			return false;
		}
		double position[3];
		for (int axis = 0; axis < 3; ++axis) {
			const char *field = axis == 0 ? "x" : axis == 1 ? "y" : "z";
			lua_getfield(L, -1, field);
			position[axis] = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(position[axis])) {
				lua_pop(L, 1);
				context.players.clear();
				return false;
			}
		}
		lua_pop(L, 1);
		context.players.push_back({position[0], position[1], position[2]});
	}
	if (context.player_cursor >= count)
		context.player_cursor = 0;
	context.scan_progress = 0;
	context.region_scan_checks = 0;
	context.region_scan_limit = std::min<std::size_t>(8, context.region_blocks.size());
	if (context.region_cursor >= context.region_blocks.size())
		context.region_cursor = 0;
	return true;
}

void rememberRegionBlock(
		FmMobSpawnBlockContext &context, const FmMobSpawnBlockContext::Block &block)
{
	if (context.region_block_keys.count(block))
		return;
	constexpr std::size_t max_blocks = 4096;
	if (context.region_blocks.size() >= max_blocks) {
		const auto evicted = context.region_blocks[context.region_cursor];
		context.region_block_keys.erase(evicted);
		context.region_blocks.erase(
				context.region_blocks.begin() + context.region_cursor);
		if (context.region_cursor >= context.region_blocks.size())
			context.region_cursor = 0;
	}
	context.region_blocks.push_back(block);
	context.region_block_keys.insert(block);
}

bool tableHasKey(lua_State *L, int table, const std::string &key)
{
	lua_pushlstring(L, key.data(), key.size());
	lua_rawget(L, table);
	const bool present = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return present;
}

bool seenHasKey(lua_State *L, int table, const std::string &key,
		const FmMobSpawnBlockContext &context, bool native_seen)
{
	return native_seen ? context.seen_spawn_keys.contains(key)
					   : tableHasKey(L, table, key);
}

void markSeen(lua_State *L, int table, const std::string &key,
		FmMobSpawnBlockContext &context, bool native_seen)
{
	if (native_seen) {
		context.seen_spawn_keys.insert(key);
		return;
	}
	lua_pushlstring(L, key.data(), key.size());
	lua_pushboolean(L, true);
	lua_rawset(L, table);
}

bool recentHasKey(lua_State *L, int index, const std::string &key)
{
	if (auto *context = testRecentContext(L, index))
		return context->entries.find(key) != context->entries.end();
	return lua_istable(L, index) && tableHasKey(L, index, key);
}

std::string blockKey(std::int64_t x, std::int64_t y, std::int64_t z)
{
	return std::to_string(x) + ":" + std::to_string(y) + ":" + std::to_string(z);
}

std::int64_t spawnCell(std::int64_t coordinate, int block_size, int cell_size)
{
	if (cell_size <= 0)
		return coordinate;
	const double center = static_cast<double>(coordinate) * block_size + block_size / 2;
	return static_cast<std::int64_t>(std::floor(center / cell_size));
}

std::string spawnKey(const std::string &species, std::int64_t x, std::int64_t y,
		std::int64_t z, int block_size, int landmark_cell_size)
{
	return species + "@" +
		   blockKey(spawnCell(x, block_size, landmark_cell_size),
				   spawnCell(y, block_size, landmark_cell_size),
				   spawnCell(z, block_size, landmark_cell_size));
}

v3bpos_t nodeBlockPosition(const v3pos_t &position)
{
	const auto block = [](pos_t node) {
		pos_t result = node / MAP_BLOCKSIZE;
		if (node % MAP_BLOCKSIZE < 0)
			--result;
		return static_cast<bpos_t>(result);
	};
	return {block(position.X), block(position.Y), block(position.Z)};
}

void pushEmptyResult(lua_State *L, bool valid, std::size_t checks, bool budget_exhausted,
		bool scan_complete, std::size_t region_count)
{
	lua_pushboolean(L, valid);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushnil(L);
	lua_pushinteger(L, static_cast<lua_Integer>(checks));
	lua_pushboolean(L, budget_exhausted);
	lua_pushboolean(L, scan_complete);
	lua_pushinteger(L, static_cast<lua_Integer>(region_count));
}

void pushFoundResult(lua_State *L, std::int64_t x, std::int64_t y, std::int64_t z,
		const std::string &key, std::size_t player_index, std::size_t checks,
		bool scan_complete, std::size_t region_count, int block_size,
		int landmark_cell_size)
{
	lua_pushboolean(L, true);
	lua_pushinteger(L, static_cast<lua_Integer>(x));
	lua_pushinteger(L, static_cast<lua_Integer>(y));
	lua_pushinteger(L, static_cast<lua_Integer>(z));
	lua_pushinteger(
			L, static_cast<lua_Integer>(spawnCell(x, block_size, landmark_cell_size)));
	lua_pushinteger(
			L, static_cast<lua_Integer>(spawnCell(y, block_size, landmark_cell_size)));
	lua_pushinteger(
			L, static_cast<lua_Integer>(spawnCell(z, block_size, landmark_cell_size)));
	lua_pushlstring(L, key.data(), key.size());
	lua_pushinteger(L, static_cast<lua_Integer>(player_index + 1));
	lua_pushinteger(L, static_cast<lua_Integer>(checks));
	lua_pushboolean(L, false);
	lua_pushboolean(L, scan_complete);
	lua_pushinteger(L, static_cast<lua_Integer>(region_count));
}
}

int ModApiFmMob::l_native_mob_recent_spawn_context(lua_State *L)
{
	const lua_Integer capacity = luaL_checkinteger(L, 1);
	if (capacity < 1 || capacity > 65536) {
		lua_pushnil(L);
		return 1;
	}
	void *storage = lua_newuserdata(L, sizeof(FmMobRecentSpawnContext));
	new (storage) FmMobRecentSpawnContext();
	auto *context = static_cast<FmMobRecentSpawnContext *>(storage);
	context->capacity = static_cast<std::size_t>(capacity);
	if (luaL_newmetatable(L, FM_MOB_RECENT_SPAWN_CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcRecentContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_recent_spawn_remember(lua_State *L)
{
	auto *context = testRecentContext(L, 1);
	if (!context || !lua_isstring(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::string key(lua_tostring(L, 2));
	const lua_Integer expires = luaL_checkinteger(L, 3);
	rememberRecent(*context, key, expires);
	lua_pushinteger(L, static_cast<lua_Integer>(context->entries.size()));
	return 1;
}

int ModApiFmMob::l_native_mob_recent_spawn_mark(lua_State *L)
{
	auto *context = testRecentContext(L, 1);
	if (!context || !lua_isstring(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const char *kind = luaL_checkstring(L, 4);
	lua_Integer holdoff = 0;
	if (std::string_view(kind) == "success")
		holdoff = 6;
	else if (std::string_view(kind) == "failure")
		holdoff = 3;
	else if (std::string_view(kind) == "retry")
		holdoff = 1;
	else {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Integer cycle = luaL_checkinteger(L, 3);
	const lua_Integer expires = cycle > std::numeric_limits<lua_Integer>::max() - holdoff
										? std::numeric_limits<lua_Integer>::max()
										: cycle + holdoff;
	const std::string key(lua_tostring(L, 2));
	rememberRecent(*context, key, expires);
	lua_pushinteger(L, static_cast<lua_Integer>(context->entries.size()));
	return 1;
}

int ModApiFmMob::l_native_mob_recent_spawn_prune(lua_State *L)
{
	auto *context = testRecentContext(L, 1);
	if (!context) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer cycle = luaL_checkinteger(L, 2);
	lua_pushinteger(L, static_cast<lua_Integer>(pruneRecent(*context, cycle)));
	return 1;
}

int ModApiFmMob::l_native_mob_recent_spawn_contains(lua_State *L)
{
	const std::string key(luaL_checkstring(L, 2));
	lua_pushboolean(L, recentHasKey(L, 1, key));
	return 1;
}

int ModApiFmMob::l_native_mob_recent_spawn_export(lua_State *L)
{
	auto *context = testRecentContext(L, 1);
	if (!context) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, static_cast<int>(context->entries.size()));
	for (const auto &[key, entry] : context->entries) {
		lua_pushlstring(L, key.data(), key.size());
		lua_pushinteger(L, entry->first);
		lua_rawset(L, -3);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_block_context(lua_State *L)
{
	const lua_Number max_distance = luaL_checknumber(L, 1);
	const lua_Integer block_size = luaL_checkinteger(L, 2);
	if (!std::isfinite(max_distance) || max_distance < 0 || max_distance > 256 ||
			block_size != MAP_BLOCKSIZE) {
		lua_pushnil(L);
		return 1;
	}

	FmMobSpawnBlockContext context;
	context.block_size = static_cast<int>(block_size);
	const double region_margin = max_distance + block_size;
	context.region_margin_squared = region_margin * region_margin;
	const int max_radius = static_cast<int>(std::ceil(max_distance / block_size)) + 1;
	const double max_distance_with_margin = max_distance + 1.0;
	const double max_distance_squared =
			max_distance_with_margin * max_distance_with_margin;
	for (int radius = 0; radius <= max_radius; ++radius) {
		for (int y = -radius; y <= radius; ++y) {
			for (int x = -radius; x <= radius; ++x) {
				for (int z = -radius; z <= radius; ++z) {
					if (std::max({std::abs(x), std::abs(y), std::abs(z)}) != radius)
						continue;
					const double gap_x = std::max(std::abs(x) - 1, 0) * block_size;
					const double gap_y = std::max(std::abs(y) - 1, 0) * block_size;
					const double gap_z = std::max(std::abs(z) - 1, 0) * block_size;
					if (gap_x * gap_x + gap_y * gap_y + gap_z * gap_z <=
							max_distance_squared)
						context.offsets.push_back({x, y, z});
				}
			}
		}
	}
	if (context.offsets.empty()) {
		lua_pushnil(L);
		return 1;
	}
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnBlockContext));
	new (storage) FmMobSpawnBlockContext(std::move(context));
	if (luaL_newmetatable(L, FM_MOB_SPAWN_BLOCK_CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_block_context_from_rules(lua_State *L)
{
	if (!lua_isnumber(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number max_distance = fmMobMaximumSpawnDistance(L, 1);
	if (!std::isfinite(max_distance)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushcfunction(L, l_native_mob_spawn_block_context);
	lua_pushnumber(L, max_distance);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	return 1;
}

namespace
{
bool refreshSpawnBlockContext(
		lua_State *L, int context_arg, int players_arg, int cycle_arg)
{
	auto *context = testContext(L, context_arg);
	bool valid = context && refreshPlayers(L, players_arg, *context);
	if (valid && !lua_isnoneornil(L, cycle_arg)) {
		if (lua_type(L, cycle_arg) != LUA_TNUMBER ||
				!std::isfinite(lua_tonumber(L, cycle_arg)) ||
				std::floor(lua_tonumber(L, cycle_arg)) != lua_tonumber(L, cycle_arg) ||
				lua_tonumber(L, cycle_arg) < 0 ||
				lua_tonumber(L, cycle_arg) > std::numeric_limits<std::int32_t>::max()) {
			valid = false;
		} else {
			const lua_Integer cycle = lua_tointeger(L, cycle_arg);
			if (!context->has_seen_spawn_cycle || context->seen_spawn_cycle != cycle) {
				context->seen_spawn_keys.clear();
				context->seen_spawn_cycle = cycle;
				context->has_seen_spawn_cycle = true;
			}
		}
	}
	return valid;
}
} // namespace

int ModApiFmMob::l_native_mob_spawn_block_context_refresh(lua_State *L)
{
	lua_pushboolean(L, refreshSpawnBlockContext(L, 1, 2, 3));
	return 1;
}

int ModApiFmMob::l_native_mob_next_spawn_block(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testContext(L, 1);
	const bool native_seen = context && context->has_seen_spawn_cycle && lua_isnil(L, 2);
	if (!env || !context || (!native_seen && !lua_istable(L, 2)) ||
			(!lua_istable(L, 3) && !testRecentContext(L, 3)) || !lua_isstring(L, 4)) {
		pushEmptyResult(L, false, 0, false, false, 0);
		return 13;
	}
	if (!native_seen)
		luaL_checktype(L, 2, LUA_TTABLE); // compatibility seen species keys
	if (!testRecentContext(L, 3))
		luaL_checktype(L, 3, LUA_TTABLE); // compatibility recent species keys
	const std::string species(lua_tostring(L, 4));
	const lua_Integer max_checks = luaL_checkinteger(L, 5);
	if (max_checks < 0) {
		pushEmptyResult(L, false, 0, false, false, context->region_blocks.size());
		return 13;
	}
	int landmark_cell_size = 0;
	if (!lua_isnoneornil(L, 6)) {
		const lua_Integer value = luaL_checkinteger(L, 6);
		if (value < 0 || value > 4096 ||
				(value != 0 && (value < 64 || value % MAP_BLOCKSIZE != 0))) {
			pushEmptyResult(L, false, 0, false, false, context->region_blocks.size());
			return 13;
		}
		landmark_cell_size = static_cast<int>(value);
	}
	const bool native_cooldowns = fm_mob_spawn_cooldowns::isContext(L, 7);
	const bool have_cooldowns = lua_istable(L, 7) || native_cooldowns;
	if (!lua_isnoneornil(L, 7) && !have_cooldowns) {
		pushEmptyResult(L, false, 0, false, false, context->region_blocks.size());
		return 13;
	}
	const auto cooldownHasKey = [L, native_cooldowns, have_cooldowns](
										const std::string &key) {
		if (native_cooldowns) {
			const auto result = fm_mob_spawn_cooldowns::contains(L, 7, key);
			return result.value_or(false);
		}
		return have_cooldowns && tableHasKey(L, 7, key);
	};
	if (context->players.empty()) {
		pushEmptyResult(L, true, 0, false, true, context->region_blocks.size());
		return 13;
	}
	if (max_checks == 0) {
		pushEmptyResult(L, true, 0, true, false, context->region_blocks.size());
		return 13;
	}
	context->player_cursor %= context->players.size();
	context->offset_cursor %= context->offsets.size();
	const std::size_t full_cycle = context->players.size() * context->offsets.size();
	const std::size_t scan_limit =
			context->offsets.empty() ? 0
									 : std::min<std::size_t>(full_cycle,
											   static_cast<std::size_t>(max_checks));
	const pos_t limit = fm_mob_limits::max_position_nodes;
	std::size_t checks = 0;
	while (context->region_scan_checks < context->region_scan_limit &&
			context->region_scan_checks < 8 &&
			checks < static_cast<std::size_t>(max_checks) &&
			!context->region_blocks.empty()) {
		if (context->region_cursor >= context->region_blocks.size())
			context->region_cursor = 0;
		const std::size_t region_index = context->region_cursor;
		const auto block = context->region_blocks[region_index];
		context->region_cursor = (region_index + 1) % context->region_blocks.size();
		++context->region_scan_checks;
		++checks;
		const std::int64_t half = context->block_size / 2;
		const std::int64_t node_x =
				static_cast<std::int64_t>(block.x) * context->block_size + half;
		const std::int64_t node_y =
				static_cast<std::int64_t>(block.y) * context->block_size + half;
		const std::int64_t node_z =
				static_cast<std::int64_t>(block.z) * context->block_size + half;
		std::size_t nearest_player = 0;
		double nearest_distance = std::numeric_limits<double>::infinity();
		for (const auto &player : context->players) {
			const double dx = node_x - player.x;
			const double dy = node_y - player.y;
			const double dz = node_z - player.z;
			const double distance = dx * dx + dy * dy + dz * dz;
			if (distance < nearest_distance) {
				nearest_distance = distance;
				nearest_player =
						static_cast<std::size_t>(&player - context->players.data());
			}
		}
		const bool near_player = nearest_distance <= context->region_margin_squared;
		const v3pos_t center(static_cast<pos_t>(node_x), static_cast<pos_t>(node_y),
				static_cast<pos_t>(node_z));
		if (!near_player || !env->isActiveBlock(nodeBlockPosition(center))) {
			context->region_block_keys.erase(block);
			context->region_blocks.erase(context->region_blocks.begin() + region_index);
			if (context->region_blocks.empty())
				context->region_cursor = 0;
			else
				context->region_cursor = region_index % context->region_blocks.size();
			continue;
		}
		const std::string key = spawnKey(species, block.x, block.y, block.z,
				context->block_size, landmark_cell_size);
		if (seenHasKey(L, 2, key, *context, native_seen) || recentHasKey(L, 3, key))
			continue;
		if (cooldownHasKey(key)) {
			markSeen(L, 2, key, *context, native_seen);
			continue;
		}
		if (native_seen)
			markSeen(L, 2, key, *context, true);
		pushFoundResult(L, block.x, block.y, block.z, key, nearest_player, checks, false,
				context->region_blocks.size(), context->block_size, landmark_cell_size);
		return 13;
	}
	if (checks >= static_cast<std::size_t>(max_checks)) {
		pushEmptyResult(L, true, checks, true, false, context->region_blocks.size());
		return 13;
	}
	while (checks < scan_limit) {
		const std::size_t player_index = context->player_cursor;
		const auto &player = context->players[player_index];
		const auto &offset = context->offsets[context->offset_cursor];
		context->player_cursor = (context->player_cursor + 1) % context->players.size();
		if (context->player_cursor == 0)
			context->offset_cursor =
					(context->offset_cursor + 1) % context->offsets.size();
		++context->scan_progress;
		const bool cycle_complete = context->scan_progress >= full_cycle;
		if (cycle_complete)
			context->scan_progress = 0;
		++checks;

		const double center_x = std::floor(player.x / context->block_size);
		const double center_y = std::floor(player.y / context->block_size);
		const double center_z = std::floor(player.z / context->block_size);
		const double x_value = center_x + offset.x;
		const double y_value = center_y + offset.y;
		const double z_value = center_z + offset.z;
		const double int32_min = std::numeric_limits<std::int32_t>::min();
		const double int32_max = std::numeric_limits<std::int32_t>::max();
		if (!std::isfinite(x_value) || !std::isfinite(y_value) ||
				!std::isfinite(z_value) || x_value < int32_min || x_value > int32_max ||
				y_value < int32_min || y_value > int32_max || z_value < int32_min ||
				z_value > int32_max)
			continue;
		const auto x = static_cast<std::int64_t>(x_value);
		const auto y = static_cast<std::int64_t>(y_value);
		const auto z = static_cast<std::int64_t>(z_value);
		const std::string key =
				spawnKey(species, x, y, z, context->block_size, landmark_cell_size);
		if (seenHasKey(L, 2, key, *context, native_seen) || recentHasKey(L, 3, key))
			continue;

		const std::int64_t half = context->block_size / 2;
		const std::int64_t node_x = x * context->block_size + half;
		const std::int64_t node_y = y * context->block_size + half;
		const std::int64_t node_z = z * context->block_size + half;
		if (node_x < -limit || node_x > limit || node_y < -limit || node_y > limit ||
				node_z < -limit || node_z > limit)
			continue;
		const v3pos_t center(static_cast<pos_t>(node_x), static_cast<pos_t>(node_y),
				static_cast<pos_t>(node_z));
		if (!env->isActiveBlock(nodeBlockPosition(center)))
			continue;
		if (cooldownHasKey(key)) {
			markSeen(L, 2, key, *context, native_seen);
			continue;
		}
		if (native_seen)
			markSeen(L, 2, key, *context, true);
		const FmMobSpawnBlockContext::Block block{static_cast<std::int32_t>(x),
				static_cast<std::int32_t>(y), static_cast<std::int32_t>(z)};
		rememberRegionBlock(*context, block);
		pushFoundResult(L, x, y, z, key, player_index, checks, cycle_complete,
				context->region_blocks.size(), context->block_size, landmark_cell_size);
		return 13;
	}
	const bool region_complete =
			context->region_scan_checks >= context->region_scan_limit ||
			context->region_blocks.empty();
	const bool scan_complete =
			region_complete && (context->offsets.empty() || context->scan_progress == 0);
	const bool budget_exhausted =
			!scan_complete && checks >= static_cast<std::size_t>(max_checks);
	pushEmptyResult(L, true, checks, budget_exhausted, scan_complete,
			context->region_blocks.size());
	return 13;
}

// Retry occupied marker candidates without returning to the Lua scheduler for
// each candidate; marker changes and persistence commit inside the resolver.
int ModApiFmMob::l_native_mob_next_available_spawn_block(lua_State *L)
{
	auto *context = testContext(L, 1);
	auto *budget = testFmMobSpawnSchedulerContext(L, 5);
	if (!context || !lua_istable(L, 8) || !lua_isnumber(L, 9) || !lua_isnumber(L, 10) ||
			(!lua_isnoneornil(L, 11) && !lua_isuserdata(L, 11)) ||
			!lua_isfunction(L, 12)) {
		pushEmptyResult(L, false, 0, false, false, 0);
		return 13;
	}
	if (!budget || budget->block_limit <= 0) {
		pushEmptyResult(L, false, 0, false, false, 0);
		return 13;
	}
	const lua_Integer max_checks = budget->block_limit - budget->block_checks;
	if (max_checks <= 0) {
		budget->block_budget_exhausted = true;
		pushEmptyResult(L, false, 0, false, false, 0);
		return 13;
	}
	const int base_top = lua_gettop(L);
	lua_Integer total_checks = 0;
	const auto commit_budget = [&](bool exhausted) {
		budget->block_checks += total_checks;
		if (exhausted || budget->block_checks >= budget->block_limit)
			budget->block_budget_exhausted = true;
	};
	for (;;) {
		const lua_Integer remaining = max_checks - total_checks;
		const int call_top = lua_gettop(L);
		lua_pushcfunction(L, ModApiFmMob::l_native_mob_next_spawn_block);
		for (int i = 1; i <= 7; ++i) {
			if (i == 5)
				lua_pushinteger(L, remaining);
			else
				lua_pushvalue(L, i);
		}
		if (lua_pcall(L, 7, 13, 0) != 0) {
			lua_settop(L, base_top);
			commit_budget(false);
			pushEmptyResult(L, false, total_checks, false, false, 0);
			return 13;
		}
		const int result = call_top + 1;
		const lua_Number checks_number = lua_tonumber(L, result + 9);
		if (lua_type(L, result) != LUA_TBOOLEAN || !lua_toboolean(L, result) ||
				!std::isfinite(checks_number) || checks_number < 0 ||
				std::floor(checks_number) != checks_number || checks_number > remaining ||
				lua_type(L, result + 10) != LUA_TBOOLEAN ||
				lua_type(L, result + 11) != LUA_TBOOLEAN ||
				!lua_isnumber(L, result + 12)) {
			lua_settop(L, base_top);
			commit_budget(false);
			pushEmptyResult(L, false, total_checks, false, false, 0);
			return 13;
		}
		const auto checks = static_cast<lua_Integer>(checks_number);
		const bool has_candidate = !lua_isnil(L, result + 1);
		if (!has_candidate) {
			total_checks += checks;
			const bool exhausted = lua_toboolean(L, result + 10);
			const bool complete = lua_toboolean(L, result + 11);
			if (exhausted || complete || checks == 0 || total_checks >= max_checks) {
				const bool budget_exhausted =
						exhausted ||
						(!complete && (total_checks >= max_checks || checks == 0));
				commit_budget(budget_exhausted);
				lua_pushinteger(L, total_checks);
				lua_replace(L, result + 9);
				lua_pushboolean(L, budget_exhausted);
				lua_replace(L, result + 10);
				return 13;
			}
			lua_settop(L, base_top);
			continue;
		}
		bool valid_candidate = lua_type(L, result + 7) == LUA_TSTRING;
		for (int i : {1, 2, 3, 4, 5, 6, 8}) {
			const lua_Number value = lua_tonumber(L, result + i);
			if (!lua_isnumber(L, result + i) || !std::isfinite(value) ||
					std::floor(value) != value)
				valid_candidate = false;
		}
		const lua_Number player_index = lua_tonumber(L, result + 8);
		if (player_index < 1 || player_index > context->players.size() ||
				lua_type(L, result + 12) != LUA_TNUMBER ||
				!std::isfinite(lua_tonumber(L, result + 12)) ||
				lua_tonumber(L, result + 12) < 0 ||
				std::floor(lua_tonumber(L, result + 12)) != lua_tonumber(L, result + 12))
			valid_candidate = false;
		if (!valid_candidate || checks == 0) {
			lua_settop(L, base_top);
			commit_budget(false);
			pushEmptyResult(L, false, total_checks, false, false, 0);
			return 13;
		}
		lua_pushcfunction(L, ModApiFmMob::l_native_mob_spawn_marker_resolve_and_save);
		lua_pushvalue(L, 8);
		lua_pushvalue(L, result + 7);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 9);
		lua_pushvalue(L, 10);
		lua_pushvalue(L, 11);
		lua_pushvalue(L, 12);
		if (lua_pcall(L, 7, 1, 0) != 0) {
			lua_settop(L, base_top);
			commit_budget(false);
			pushEmptyResult(L, false, total_checks, false, false, 0);
			return 13;
		}
		const bool occupied = lua_toboolean(L, -1);
		lua_pop(L, 1);
		total_checks += checks;
		if (!occupied) {
			if (auto *recent = testRecentContext(L, 3)) {
				const lua_Integer cycle =
						context->has_seen_spawn_cycle ? context->seen_spawn_cycle : 0;
				const lua_Integer expires =
						cycle == std::numeric_limits<lua_Integer>::max() ? cycle
																		 : cycle + 1;
				rememberRecent(
						*recent, std::string(lua_tostring(L, result + 7)), expires);
			}
			commit_budget(false);
			lua_pushinteger(L, total_checks);
			lua_replace(L, result + 9);
			return 13;
		}
		const bool exhausted = lua_toboolean(L, result + 10);
		const bool complete = lua_toboolean(L, result + 11);
		const lua_Integer region_count = lua_tointeger(L, result + 12);
		lua_settop(L, base_top);
		if (exhausted || complete || total_checks >= max_checks) {
			const bool budget_exhausted =
					exhausted || (!complete && total_checks >= max_checks);
			commit_budget(budget_exhausted);
			pushEmptyResult(L, true, total_checks, budget_exhausted, complete,
					static_cast<std::size_t>(region_count));
			return 13;
		}
	}
}

int ModApiFmMob::l_native_mob_select_spawn_block(lua_State *L)
{
	auto *context = testContext(L, 1);
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 6);
	const auto push_empty = [L](lua_Integer region_count, const char *reason) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushinteger(L, region_count);
		lua_pushstring(L, reason);
		return 6;
	};
	if (!context || !scheduler || !lua_istable(L, 2) || !testRecentContext(L, 4) ||
			!lua_isstring(L, 5) || !lua_isnumber(L, 3) ||
			!std::isfinite(lua_tonumber(L, 3)) ||
			std::floor(lua_tonumber(L, 3)) != lua_tonumber(L, 3) ||
			lua_tonumber(L, 3) < 0 || !lua_isnumber(L, 7) ||
			!fm_mob_spawn_cooldowns::isContext(L, 8) || !lua_istable(L, 9) ||
			!lua_isnumber(L, 10) || !std::isfinite(lua_tonumber(L, 10)) ||
			!lua_isnumber(L, 11) || !std::isfinite(lua_tonumber(L, 11)) ||
			(!lua_isnil(L, 12) && !lua_isuserdata(L, 12)) || !lua_isfunction(L, 13)) {
		if (scheduler)
			scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}
	if (lua_objlen(L, 2) == 0)
		return push_empty(0, "no_candidate_block");
	const int base_top = lua_gettop(L);

	lua_pushcfunction(L, l_native_mob_spawn_block_context_refresh);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	const bool refresh_ok = lua_pcall(L, 3, 1, 0) == 0;
	const bool refreshed = refresh_ok && lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!refreshed) {
		scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}

	lua_pushcfunction(L, l_native_mob_next_available_spawn_block);
	lua_pushvalue(L, 1);
	lua_pushnil(L); // Native seen keys live in the per-cycle context.
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, 10);
	lua_pushvalue(L, 11);
	lua_pushvalue(L, 12);
	lua_pushvalue(L, 13);
	if (lua_pcall(L, 12, 13, 0) != 0) {
		lua_settop(L, base_top);
		scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}
	const int result = base_top + 1;
	const lua_Number region_number = lua_tonumber(L, result + 12);
	const bool valid_result =
			lua_isboolean(L, result) && lua_toboolean(L, result) &&
			lua_isnumber(L, result + 9) && std::isfinite(lua_tonumber(L, result + 9)) &&
			lua_tonumber(L, result + 9) >= 0 &&
			std::floor(lua_tonumber(L, result + 9)) == lua_tonumber(L, result + 9) &&
			lua_isboolean(L, result + 10) && lua_isboolean(L, result + 11) &&
			lua_isnumber(L, result + 12) && std::isfinite(region_number) &&
			region_number >= 0 &&
			region_number <=
					static_cast<lua_Number>(std::numeric_limits<lua_Integer>::max()) &&
			std::floor(region_number) == region_number;
	if (!valid_result) {
		lua_settop(L, base_top);
		scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}
	const lua_Integer region_count = static_cast<lua_Integer>(region_number);
	if (lua_isnil(L, result + 1)) {
		const char *reason = scheduler->native_unavailable
									 ? "native_block_scan_unavailable"
							 : scheduler->block_budget_exhausted ? "block_scan_budget"
																 : "no_candidate_block";
		lua_settop(L, base_top);
		return push_empty(region_count, reason);
	}
	const auto integer_at = [L, result](int offset) {
		if (!lua_isnumber(L, result + offset))
			return false;
		const lua_Number value = lua_tonumber(L, result + offset);
		return std::isfinite(value) &&
			   value >=
					   static_cast<lua_Number>(std::numeric_limits<lua_Integer>::min()) &&
			   value <=
					   static_cast<lua_Number>(std::numeric_limits<lua_Integer>::max()) &&
			   std::floor(value) == value;
	};
	if (!integer_at(1) || !integer_at(2) || !integer_at(3) || !integer_at(4) ||
			!integer_at(5) || !integer_at(6) || !integer_at(8) ||
			!lua_isstring(L, result + 7)) {
		lua_settop(L, base_top);
		scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}
	const lua_Integer player_index = lua_tointeger(L, result + 8);
	if (player_index < 1 || player_index > static_cast<lua_Integer>(lua_objlen(L, 2))) {
		lua_settop(L, base_top);
		scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}
	lua_rawgeti(L, 2, static_cast<int>(player_index));
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_settop(L, base_top);
		scheduler->native_unavailable = true;
		return push_empty(0, "native_block_scan_unavailable");
	}
	const int player = lua_gettop(L);

	const auto push_block = [L, result](int x_offset, int y_offset, int z_offset) {
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, lua_tonumber(L, result + x_offset));
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, lua_tonumber(L, result + y_offset));
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, lua_tonumber(L, result + z_offset));
		lua_setfield(L, -2, "z");
	};
	push_block(1, 2, 3);
	lua_pushvalue(L, player);
	push_block(4, 5, 6);
	lua_pushvalue(L, result + 7);
	lua_pushinteger(L, region_count);
	lua_pushnil(L);
	return 6;
}
