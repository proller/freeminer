// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_mob_lua_stat_definition.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <string_view>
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

namespace
{
struct FmMobSpawnAdmissionDefinition
{
	int species_limit = 0;
	int block_limit = 0;
	int region_limit = 0;
	int category_limit = 0;
	std::string category;
	int managed_category_limit = 0;
	std::string managed_category;
	float region_radius = 0.0f;
	std::vector<FmMobStatDefinition> stat_defaults;
};

std::unordered_map<std::string, FmMobSpawnAdmissionDefinition>
		g_mob_spawn_admission_definitions;

bool validMobTag(const std::string &tag, bool allow_empty)
{
	if (tag.size() > 64 || (tag.empty() && !allow_empty))
		return false;
	return tag.find_first_not_of(
				   "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:-") ==
		   std::string::npos;
}

v3bpos_t nodeBlockPosition(v3pos_t pos)
{
	const auto block = [](pos_t node) {
		pos_t result = node / MAP_BLOCKSIZE;
		if (node % MAP_BLOCKSIZE < 0)
			--result;
		return static_cast<bpos_t>(result);
	};
	return {block(pos.X), block(pos.Y), block(pos.Z)};
}

int pushMobSpawnFailure(lua_State *L, const std::string &reason,
		bool population_limited = false, bool stops_cycle = false,
		bool stops_scheduler = false)
{
	lua_pushnil(L);
	lua_pushlstring(L, reason.data(), reason.size());
	lua_pushboolean(L, population_limited);
	lua_pushboolean(L, stops_cycle);
	constexpr std::string_view prefix = "population_limit:";
	if (population_limited && reason.compare(0, prefix.size(), prefix) == 0)
		lua_pushlstring(L, reason.data() + prefix.size(), reason.size() - prefix.size());
	else
		lua_pushnil(L);
	lua_pushboolean(L, stops_scheduler);
	lua_pushnil(L);
	return 7;
}

std::optional<double> readOptionalMobNumber(
		lua_State *L, int options, const char *field, double minimum, double maximum)
{
	lua_getfield(L, options, field);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return std::nullopt;
	}
	if (lua_type(L, -1) != LUA_TNUMBER)
		throw LuaError(
				std::string("add_native_mob: options.") + field + " must be numeric");
	const double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(value) || value < minimum || value > maximum)
		throw LuaError(
				std::string("add_native_mob: options.") + field + " is out of range");
	return value;
}

void readMobOverrides(lua_State *L, int options, FmMobInstanceOverrides &overrides)
{
	const auto hunger = readOptionalMobNumber(L, options, "initial_hunger", 0.0, 100.0);
	if (hunger)
		overrides.initial_hunger = static_cast<float>(*hunger);
	const auto level = readOptionalMobNumber(L, options, "level", 0.0, 65535.0);
	if (level) {
		if (std::floor(*level) != *level)
			throw LuaError("add_native_mob: options.level must be an integer");
		overrides.level = static_cast<u16>(*level);
	}
	const auto scale = readOptionalMobNumber(L, options, "visual_scale", 0.1, 4.0);
	if (scale)
		overrides.visual_scale = static_cast<float>(*scale);

	lua_getfield(L, options, "scale_collisionbox");
	if (!lua_isnil(L, -1)) {
		if (!lua_isboolean(L, -1))
			throw LuaError("add_native_mob: options.scale_collisionbox must be boolean");
		overrides.scale_collisionbox = lua_toboolean(L, -1);
	}
	lua_pop(L, 1);
	lua_getfield(L, options, "home");
	if (!lua_isnil(L, -1))
		overrides.home = oposToPos(checkOposPos(L, -1), BS);
	lua_pop(L, 1);
	lua_getfield(L, options, "faction");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING || !validMobTag(lua_tostring(L, -1), true))
			throw LuaError("add_native_mob: options.faction is invalid");
		overrides.faction = std::string(lua_tostring(L, -1));
	}
	lua_pop(L, 1);
	lua_getfield(L, options, "groups");
	if (!lua_isnil(L, -1)) {
		luaL_checktype(L, -1, LUA_TTABLE);
		const int groups = lua_gettop(L);
		const size_t count = lua_objlen(L, groups);
		if (count > 16)
			throw LuaError("add_native_mob: options.groups exceeds 16 entries");
		std::vector<std::string> values;
		values.reserve(count);
		for (size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, groups, i);
			if (lua_type(L, -1) != LUA_TSTRING ||
					!validMobTag(lua_tostring(L, -1), false))
				throw LuaError("add_native_mob: options.groups contains an invalid tag");
			values.emplace_back(lua_tostring(L, -1));
			lua_pop(L, 1);
		}
		overrides.groups = std::move(values);
	}
	lua_pop(L, 1);
}
void readMobInitialStats(lua_State *L, int options,
		const std::vector<FmMobStatDefinition> &definitions, FmMobInstanceOverrides &out)
{
	lua_getfield(L, options, "initial_stats");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	luaL_checktype(L, -1, LUA_TTABLE);
	const int values = lua_gettop(L);
	for (lua_pushnil(L); lua_next(L, values);) {
		if (out.initial_stats.size() >= 16 || lua_type(L, -2) != LUA_TSTRING ||
				lua_type(L, -1) != LUA_TNUMBER)
			throw LuaError("add_native_mob: options.initial_stats is invalid");
		const std::string id = lua_tostring(L, -2);
		const lua_Number amount = lua_tonumber(L, -1);
		const auto it = std::find_if(definitions.begin(), definitions.end(),
				[&](const auto &definition) { return definition.id == id; });
		if (!fm_mob_valid_stat_id(id) || it == definitions.end() ||
				!std::isfinite(amount))
			throw LuaError("add_native_mob: options.initial_stats has an unknown stat");
		out.initial_stats.emplace_back(
				id, std::clamp(static_cast<float>(amount), it->minimum, it->maximum));
		lua_pop(L, 1);
	}
	std::sort(out.initial_stats.begin(), out.initial_stats.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	lua_pop(L, 1);
}

}

int ModApiFmMob::l_add_native_mob_impl(lua_State *L, int position_index, int name_index,
		int options_index, const FmMobNativeSpawnOptions *native_options,
		const v3opos_t *native_position, const std::string *native_name)
{
	const bool has_options = options_index > 0 && !lua_isnoneornil(L, options_index);
	Environment *base_env = getEnv(L);
	auto *env = dynamic_cast<ServerEnvironment *>(base_env);
	if (!env)
		return pushMobSpawnFailure(L, "server_environment_unavailable");
	FmMobPopulationIndex &population = env->getMobEnvironment().getMobPopulationIndex();

	const v3opos_t pos =
			native_position ? *native_position : checkOposPos(L, position_index);
	std::string name = native_name ? *native_name : readParam<std::string>(L, name_index);
	if (!name.empty() && name.front() == ':')
		name.erase(name.begin());
	if (name.find(':') == std::string::npos) {
		const std::string mod = ScriptApiBase::getCurrentModNameInsecure(L);
		if (mod.empty())
			return pushMobSpawnFailure(L, "mod_context_unavailable");
		name = mod + ":" + name;
	}
	if (name.empty() || !std::isfinite(pos.X) || !std::isfinite(pos.Y) ||
			!std::isfinite(pos.Z))
		return pushMobSpawnFailure(L, "invalid_species_or_position");
	bool wild = false;
	bool legacy_migration = false;
	std::string legacy_source_guid;
	std::string initial_state;
	FmMobInstanceOverrides overrides;
	int rule_region_limit = 0;
	float rule_region_radius = 0.0f;
	if (native_options) {
		wild = native_options->wild;
		const double limit = native_options->population_region_limit;
		if (!std::isfinite(limit) || std::floor(limit) != limit || limit < 0.0 ||
				limit > 100000.0 ||
				!std::isfinite(native_options->population_region_radius) ||
				native_options->population_region_radius < 0.0f ||
				native_options->population_region_radius > 256.0f ||
				((limit == 0.0) != (native_options->population_region_radius == 0.0f)))
			return pushMobSpawnFailure(L, "invalid_population_region_options");
		rule_region_limit = static_cast<int>(limit);
		rule_region_radius = native_options->population_region_radius;
	} else if (has_options) {
		luaL_checktype(L, options_index, LUA_TTABLE);
		lua_getfield(L, options_index, "wild");
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
			throw LuaError("add_native_mob: options.wild must be boolean");
		wild = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, options_index, "legacy_migration");
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
			throw LuaError("add_native_mob: options.legacy_migration must be boolean");
		legacy_migration = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, options_index, "legacy_source_guid");
		if (!lua_isnil(L, -1)) {
			if (lua_type(L, -1) != LUA_TSTRING || !legacy_migration)
				throw LuaError("add_native_mob: options.legacy_source_guid requires "
							   "legacy_migration and must be a string");
			size_t size = 0;
			const char *guid = lua_tolstring(L, -1, &size);
			if (size == 0 || size > 128)
				throw LuaError("add_native_mob: options.legacy_source_guid must be "
							   "1..128 bytes");
			legacy_source_guid.assign(guid, size);
		}
		lua_pop(L, 1);
		lua_getfield(L, options_index, "staticdata");
		if (!lua_isnil(L, -1)) {
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError("add_native_mob: options.staticdata must be a string");
			size_t size = 0;
			const char *state = lua_tolstring(L, -1, &size);
			if (size > 16384)
				throw LuaError("add_native_mob: options.staticdata exceeds 16384 bytes");
			initial_state.assign(state, size);
		}
		lua_pop(L, 1);
		lua_getfield(L, options_index, "npc_display_name");
		if (!lua_isnil(L, -1)) {
			if (name != "freeminer:npc" || lua_type(L, -1) != LUA_TSTRING)
				throw LuaError(
						"add_native_mob: options.npc_display_name is only valid for freeminer:npc and must be a string");
			const std::size_t length = lua_objlen(L, -1);
			if (length == 0 || length > 64)
				throw LuaError(
						"add_native_mob: options.npc_display_name must be 1..64 bytes");
			overrides.npc_display_name = std::string(lua_tostring(L, -1), length);
		}
		lua_pop(L, 1);
		lua_getfield(L, options_index, "earth_home_key");
		if (!lua_isnil(L, -1)) {
			if (name != "freeminer:npc" || lua_type(L, -1) != LUA_TSTRING)
				throw LuaError(
						"add_native_mob: options.earth_home_key is only valid for freeminer:npc and must be a string");
			const std::size_t length = lua_objlen(L, -1);
			if (length == 0 || length > 192)
				throw LuaError(
						"add_native_mob: options.earth_home_key must be 1..192 bytes");
			overrides.earth_home_key = std::string(lua_tostring(L, -1), length);
		}
		lua_pop(L, 1);
		lua_getfield(L, options_index, "village_id");
		if (!lua_isnil(L, -1)) {
			if (name != "freeminer_villagers:villager" || lua_type(L, -1) != LUA_TSTRING)
				throw LuaError("add_native_mob: options.village_id is only valid for "
							   "freeminer_villagers:villager and must be a string");
			const std::size_t length = lua_objlen(L, -1);
			const std::string id(lua_tostring(L, -1), length);
			if (id.empty() || id.size() > 64 ||
					!std::all_of(id.begin(), id.end(), [](unsigned char ch) {
						return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
							   (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
					}))
				throw LuaError("add_native_mob: options.village_id is invalid");
			overrides.village_id = id;
		}
		lua_pop(L, 1);
		lua_getfield(L, options_index, "resident_id");
		if (!lua_isnil(L, -1)) {
			if (name != "freeminer_villagers:villager" || lua_type(L, -1) != LUA_TSTRING)
				throw LuaError("add_native_mob: options.resident_id is only valid for "
							   "freeminer_villagers:villager and must be a string");
			const std::size_t length = lua_objlen(L, -1);
			const std::string id(lua_tostring(L, -1), length);
			if (id.empty() || id.size() > 64 ||
					!std::all_of(id.begin(), id.end(), [](unsigned char ch) {
						return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
							   (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
					}))
				throw LuaError("add_native_mob: options.resident_id is invalid");
			overrides.resident_id = id;
		}
		lua_pop(L, 1);
		if (overrides.village_id.has_value() != overrides.resident_id.has_value())
			throw LuaError(
					"add_native_mob: village_id and resident_id must be provided together");
		readMobOverrides(L, options_index, overrides);
	}

	// LuaEntitySAO movement and the current static-object codec use v3f/F1000.
	// Keep this first implementation inside the range that the surrounding
	// collision and persistence code can round-trip safely.
	if (std::abs(pos.X) > fm_mob_limits::max_position_world ||
			std::abs(pos.Y) > fm_mob_limits::max_position_world ||
			std::abs(pos.Z) > fm_mob_limits::max_position_world)
		return pushMobSpawnFailure(L, "position_out_of_range");

	int species_limit = 0;
	int block_limit = 0;
	int region_limit = 0;
	int category_limit = 0;
	std::string category;
	int managed_category_limit = 0;
	std::string managed_category;
	float region_radius = 0.0f;
	if (!native_options && has_options) {
		lua_getfield(L, options_index, "population_region_limit");
		const bool has_region_limit = !lua_isnil(L, -1);
		if (has_region_limit) {
			const double value = luaL_checknumber(L, -1);
			if (!std::isfinite(value) || std::floor(value) != value || value < 0 ||
					value > 100000)
				throw LuaError("add_native_mob: invalid population_region_limit");
			rule_region_limit = static_cast<int>(value);
		}
		lua_pop(L, 1);
		lua_getfield(L, options_index, "population_region_radius");
		const bool has_region_radius = !lua_isnil(L, -1);
		if (has_region_radius) {
			const double value = luaL_checknumber(L, -1);
			if (!std::isfinite(value) || value < 0 || value > 256)
				throw LuaError("add_native_mob: invalid population_region_radius");
			rule_region_radius = static_cast<float>(value);
		}
		lua_pop(L, 1);
		if (has_region_limit != has_region_radius ||
				((rule_region_limit == 0) != (rule_region_radius == 0.0f)))
			throw LuaError("add_native_mob: population region limit and radius must "
						   "be provided together");
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_registration_closed");
	const bool registration_closed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	if (!registration_closed)
		g_mob_spawn_admission_definitions.clear();
	const auto cached_definition = registration_closed
										   ? g_mob_spawn_admission_definitions.find(name)
										   : g_mob_spawn_admission_definitions.end();
	if (cached_definition != g_mob_spawn_admission_definitions.end()) {
		const auto &definition = cached_definition->second;
		species_limit = definition.species_limit;
		block_limit = definition.block_limit;
		region_limit = definition.region_limit;
		category_limit = definition.category_limit;
		region_radius = definition.region_radius;
		category = definition.category;
		managed_category_limit = definition.managed_category_limit;
		managed_category = definition.managed_category;
		if (has_options)
			readMobInitialStats(L, options_index, definition.stat_defaults, overrides);
	} else {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_native_mobs");
		lua_pushlstring(L, name.data(), name.size());
		lua_gettable(L, -2);
		if (!lua_istable(L, -1))
			return pushMobSpawnFailure(L, "unknown_species");
		getintfield(L, -1, "spawn_max_population", species_limit);
		getintfield(L, -1, "spawn_max_per_block", block_limit);
		getintfield(L, -1, "spawn_max_per_region", region_limit);
		getintfield(L, -1, "spawn_max_category_population", category_limit);
		getfloatfield(L, -1, "spawn_region_radius", region_radius);
		lua_getfield(L, -1, "spawn_category");
		if (lua_type(L, -1) == LUA_TSTRING)
			category = lua_tostring(L, -1);
		lua_pop(L, 1);
		getintfield(L, -1, "managed_max_category_population", managed_category_limit);
		lua_getfield(L, -1, "managed_category");
		if (lua_type(L, -1) == LUA_TSTRING)
			managed_category = lua_tostring(L, -1);
		lua_pop(L, 1);
		float seek_fraction = 0.85f;
		getfloatfield(L, -1, "food_seek_fraction", seek_fraction);
		FmMobDefinition stats_config;
		fm_mob_lua::readMobStatTables(
				L, -1, &stats_config, "Native mob '" + name + "'", seek_fraction);
		if (has_options)
			readMobInitialStats(L, options_index, stats_config.stat_defaults, overrides);
		if (registration_closed) {
			FmMobSpawnAdmissionDefinition cached;
			cached.species_limit = species_limit;
			cached.block_limit = block_limit;
			cached.region_limit = region_limit;
			cached.category_limit = category_limit;
			cached.category = category;
			cached.managed_category_limit = managed_category_limit;
			cached.managed_category = managed_category;
			cached.region_radius = region_radius;
			cached.stat_defaults = std::move(stats_config.stat_defaults);
			g_mob_spawn_admission_definitions.insert_or_assign(name, std::move(cached));
		}
		lua_pop(L, 3);
	}
	std::unordered_map<std::string, std::string> spawn_categories;
	std::unordered_map<std::string, std::string> managed_categories;
	const bool needs_category_counts =
			(wild && !category.empty() && category_limit > 0) ||
			(!wild && !managed_category.empty() && managed_category_limit > 0);
	if (needs_category_counts && !population.hasSpeciesCategoryCache()) {
		lua_getglobal(L, "core");
		const int core = lua_gettop(L);
		lua_getfield(L, core, "native_mob_registration_closed");
		const bool registration_closed = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, core, "registered_native_mobs");
		const int definitions = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, definitions)) {
			if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
				const std::string species = lua_tostring(L, -2);
				lua_getfield(L, -1, "spawn_category");
				if (lua_type(L, -1) == LUA_TSTRING)
					spawn_categories.emplace(species, lua_tostring(L, -1));
				lua_pop(L, 1);
				lua_getfield(L, -1, "managed_category");
				if (lua_type(L, -1) == LUA_TSTRING)
					managed_categories.emplace(species, lua_tostring(L, -1));
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 2);
		// Registration may still add or change definitions before mods_loaded.
		// Cache the category tables only after that mutation window has closed.
		if (registration_closed)
			population.cacheSpeciesCategories(
					std::move(spawn_categories), std::move(managed_categories));
	}
	const auto &spawn_category_map = population.hasSpeciesCategoryCache()
											 ? population.spawnCategories()
											 : spawn_categories;
	const auto &managed_category_map = population.hasSpeciesCategoryCache()
											   ? population.managedCategories()
											   : managed_categories;

	u32 max_active = 400;
	if (g_settings)
		g_settings->getU32NoEx("fm_mob_max_active", max_active);
	if (max_active == 0)
		return pushMobSpawnFailure(
				L, "population_limit:world_active=0/0", true, true, true);
	const v3bpos_t block_pos = nodeBlockPosition(oposToPos(pos, BS));
	const v3f region_center = oposToV3f(pos);
	const float region_radius_world = region_radius * BS;
	const float rule_region_radius_world = rule_region_radius * BS;
	size_t species_count = 0;
	size_t stored_region_count = 0;
	size_t stored_rule_region_count = 0;
	size_t stored_species_count = 0;
	size_t block_count = 0;
	size_t stored_block_count = 0;
	size_t region_count = stored_region_count;
	size_t rule_region_count = stored_rule_region_count;
	size_t mob_count = 0;
	size_t category_count = 0;
	size_t managed_category_count = 0;
	population.refresh(env->getServerMap());
	const FmMobPopulationRegionCounts stored_counts = population.countSpecies(name,
			v3opos_t::from(region_center), region_limit > 0 ? region_radius_world : 0.0f,
			rule_region_limit > 0 ? rule_region_radius_world : 0.0f, block_pos);
	const FmMobPopulationRegionCounts active_counts = population.countActiveSpecies(name,
			v3opos_t::from(region_center), region_limit > 0 ? region_radius_world : 0.0f,
			rule_region_limit > 0 ? rule_region_radius_world : 0.0f, block_pos);
	mob_count = population.activeCount();
	species_count = active_counts.species;
	block_count = active_counts.block;
	stored_species_count = stored_counts.species;
	stored_region_count = stored_counts.region;
	stored_rule_region_count = stored_counts.rule_region;
	stored_block_count = stored_counts.block;
	category_count =
			wild && !category.empty()
					? (population.hasSpeciesCategoryCache()
									  ? population.spawnCategoryPopulationCount(category)
									  : population.categoryCount(
												category, spawn_category_map) +
												population.activeCategoryCount(category,
														spawn_category_map, true))
					: 0;
	managed_category_count =
			!wild && !managed_category.empty()
					? (population.hasSpeciesCategoryCache()
									  ? population.managedCategoryPopulationCount(
												managed_category)
									  : population.managedCategoryCount(
												managed_category, managed_category_map) +
												population.activeCategoryCount(
														managed_category,
														managed_category_map, false))
					: 0;
	region_count = stored_region_count + active_counts.region;
	rule_region_count = stored_rule_region_count + active_counts.rule_region;
	std::vector<std::string> limits;
	bool stops_cycle = false;
	bool stops_scheduler = false;
	if (!legacy_migration && mob_count >= max_active) {
		limits.emplace_back("world_active=" + std::to_string(mob_count) + "/" +
							std::to_string(max_active));
		stops_cycle = true;
		stops_scheduler = true;
	}
	if (!legacy_migration && wild && category_limit > 0 &&
			category_count >= static_cast<size_t>(category_limit)) {
		limits.emplace_back("wild_category=" + std::to_string(category_count) + "/" +
							std::to_string(category_limit));
		stops_cycle = true;
	}
	if (!legacy_migration && !wild && managed_category_limit > 0 &&
			managed_category_count >= static_cast<size_t>(managed_category_limit)) {
		limits.emplace_back("managed_category=" + std::to_string(managed_category_count) +
							"/" + std::to_string(managed_category_limit));
		stops_cycle = true;
	}
	if (!legacy_migration && species_limit > 0 &&
			species_count + stored_species_count >= static_cast<size_t>(species_limit)) {
		limits.emplace_back(
				"species=" + std::to_string(species_count + stored_species_count) + "/" +
				std::to_string(species_limit));
		stops_cycle = true;
	}
	if (!legacy_migration && region_limit > 0 &&
			region_count >= static_cast<size_t>(region_limit))
		limits.emplace_back("region=" + std::to_string(region_count) + "/" +
							std::to_string(region_limit));
	if (!legacy_migration && rule_region_limit > 0 &&
			rule_region_count >= static_cast<size_t>(rule_region_limit))
		limits.emplace_back("rule_region=" + std::to_string(rule_region_count) + "/" +
							std::to_string(rule_region_limit));
	if (!legacy_migration && block_limit > 0 &&
			block_count + stored_block_count >= static_cast<size_t>(block_limit))
		limits.emplace_back(
				"mapblock=" + std::to_string(block_count + stored_block_count) + "/" +
				std::to_string(block_limit));
	if (!limits.empty()) {
		std::ostringstream reason;
		reason << "population_limit:";
		for (size_t i = 0; i < limits.size(); ++i) {
			if (i)
				reason << ',';
			reason << limits[i];
		}
		return pushMobSpawnFailure(L, reason.str(), true, stops_cycle, stops_scheduler);
	}

	auto mob = std::make_shared<FmMobSAO>(env, pos, name, wild, initial_state, overrides,
			std::shared_ptr<const fm_mob_brain::Model>{}, 0, FmMobGenome{},
			std::array<std::string, 2>{}, legacy_source_guid);
	FmMobSAO *raw = mob.get();
	if (!env->addActiveObject(mob) || raw->isGone())
		return pushMobSpawnFailure(L, "active_object_insertion_failed");
	push_objectRef(L, raw->getId());
	lua_pushnil(L);
	lua_pushboolean(L, false);
	lua_pushboolean(L, false);
	lua_pushnil(L);
	lua_pushboolean(L, false);
	const std::string &guid = raw->getGUID();
	lua_pushlstring(L, guid.data(), guid.size());
	return 7;
}

int ModApiFmMob::l_add_native_mob(lua_State *L)
{
	return l_add_native_mob_impl(L, 1, 2, 3);
}
