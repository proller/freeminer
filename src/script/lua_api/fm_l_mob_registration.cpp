// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_common.h"

int ModApiFmMob::l_register_native_mob(lua_State *L)
{
	ensureNativeMobRegistrationOpen(L, "register_native_mob");
	std::string name = readParam<std::string>(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (name.size() > 128)
		throw LuaError("register_native_mob: name exceeds 128 bytes");
	if (!name.empty() && name.front() == ':')
		name.erase(name.begin());
	if (name.find(':') == std::string::npos) {
		const std::string mod = ScriptApiBase::getCurrentModNameInsecure(L);
		if (mod.empty())
			throw LuaError("register_native_mob: use a mod-qualified name");
		name = mod + ":" + name;
	}
	if (name.empty() ||
			name.find_first_not_of(
					"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:") !=
					std::string::npos)
		throw LuaError("register_native_mob: invalid name");

	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mobs");
	lua_getfield(L, -1, name.c_str());
	if (!lua_isnil(L, -1))
		throw LuaError("register_native_mob: duplicate definition '" + name + "'");
	lua_pop(L, 1);

	lua_getfield(L, 2, "initial_properties");
	if (!lua_istable(L, -1))
		throw LuaError("register_native_mob '" + name + "' requires initial_properties");
	if (ScriptApiBase::getCurrentModNameInsecure(L) == "freeminer_mobs")
		normalizeFreeminerMobProperties(L, -1);
	lua_pop(L, 1);
	// fm: Enforce the world-level neural policy at the native definition boundary,
	// including species registered by mods other than freeminer_mobs.
	bool brain_enabled = true;
	if (g_settings)
		g_settings->getBoolNoEx("fm_mob_brain_enabled", brain_enabled);
	if (!brain_enabled) {
		lua_pushliteral(L, "rules");
		lua_setfield(L, 2, "brain_mode");
		lua_pushliteral(L, "");
		lua_setfield(L, 2, "brain_model");
		lua_pushboolean(L, false);
		lua_setfield(L, 2, "brain_inherit");
		lua_pushinteger(L, 0);
		lua_setfield(L, 2, "brain_mutation_chance");
	}
	if (brain_enabled && name.rfind("freeminer:", 0) == 0) {
		lua_getfield(L, 2, "brain_mode");
		const bool has_brain_configuration = !lua_isnil(L, -1);
		lua_pop(L, 1);
		if (!has_brain_configuration) {
			lua_getfield(L, 2, "behavior");
			const std::string behavior =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "wander";
			lua_pop(L, 1);
			const auto numeric_field = [L](const char *field) {
				lua_getfield(L, 2, field);
				const float value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0f;
				lua_pop(L, 1);
				return value;
			};
			const auto list_configured = [L](const char *field) {
				lua_getfield(L, 2, field);
				const bool configured = lua_istable(L, -1) && lua_objlen(L, -1) > 0;
				lua_pop(L, 1);
				return configured;
			};
			lua_getfield(L, 2, "swims");
			const bool swims = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, 2, "amphibious");
			const bool amphibious = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, 2, "follow_players");
			const bool follows =
					numeric_field("follow_radius") > 0.0f &&
					(lua_toboolean(L, -1) || list_configured("follow_species") ||
							list_configured("follow_factions") ||
							list_configured("follow_groups") ||
							list_configured("follow_lua_entities") ||
							list_configured("follow_lua_groups"));
			lua_pop(L, 1);
			const auto tree = fm_mob_behavior_tree::wildlife_tree(behavior, swims,
					numeric_field("home_radius") > 0.0f,
					numeric_field("hunt_damage") > 0.0f &&
							numeric_field("hunt_radius") > 0.0f,
					amphibious, follows);
			const std::string profile(
					fm_mob_behavior_tree::wildlife_profile_name(tree.kind));
			const std::string prefix = "fm_mob_" + profile;
			lua_pushcfunction(L, l_native_mob_configure_brain);
			lua_pushvalue(L, 2);
			lua_pushlstring(L, prefix.data(), prefix.size());
			if (lua_pcall(L, 2, 1, 0) != 0) {
				const char *error = lua_tostring(L, -1);
				const std::string message = error ? error : "brain configuration failed";
				lua_pop(L, 1);
				throw LuaError(message);
			}
			lua_pop(L, 1);
		}
	}
	// ===

	static const char *callbacks[] = {"on_activate", "on_deactivate", "on_punch",
			"on_rightclick", "on_death", "get_staticdata", "on_eat", "can_hunt_lua",
			"on_hunt_warning", "on_alarm", "can_hunt_player", "can_follow_player",
			"can_breed"};
	for (const char *field : callbacks) {
		lua_getfield(L, 2, field);
		if (!lua_isnil(L, -1) && !lua_isfunction(L, -1))
			throw LuaError("register_native_mob '" + name + "' field '" + field +
						   "' must be a function");
		lua_pop(L, 1);
	}
	validateNativeMobDefinition(L, 2, name, false);
	int managed_category_limit = 0;
	getintfield(L, 2, "managed_max_category_population", managed_category_limit);
	lua_getfield(L, 2, "managed_category");
	const std::string managed_category =
			lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	if (!managed_category.empty()) {
		lua_pushnil(L);
		while (lua_next(L, 4)) {
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "managed_category");
				const bool same_category = lua_type(L, -1) == LUA_TSTRING &&
										   managed_category == lua_tostring(L, -1);
				lua_pop(L, 1);
				if (same_category) {
					int existing_limit = 0;
					getintfield(L, -1, "managed_max_category_population", existing_limit);
					if (existing_limit != managed_category_limit)
						throw LuaError("Native mob managed category '" +
									   managed_category +
									   "' must use one shared population limit");
				}
			}
			lua_pop(L, 1);
		}
	}
	auto setNumberDefault = [L](const char *field, lua_Number fallback,
									const char *explicit_field = nullptr) {
		bool has_inherited_marker = false;
		bool inherited_explicit = false;
		if (explicit_field) {
			lua_getfield(L, 2, explicit_field);
			has_inherited_marker = lua_isboolean(L, -1);
			inherited_explicit = has_inherited_marker && lua_toboolean(L, -1);
			lua_pop(L, 1);
		}
		lua_getfield(L, 2, field);
		const bool use_default = lua_isnil(L, -1);
		const lua_Number value = use_default ? fallback : lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (use_default) {
			lua_pushnumber(L, fallback);
			lua_setfield(L, 2, field);
		}
		return has_inherited_marker
					   ? inherited_explicit || (!use_default && value != fallback)
					   : !use_default;
	};
	const bool has_spawn_min_temperature = setNumberDefault(
			"spawn_min_temperature", -32768.0, "_fm_spawn_min_temperature_explicit");
	const bool has_spawn_max_temperature = setNumberDefault(
			"spawn_max_temperature", 32767.0, "_fm_spawn_max_temperature_explicit");
	lua_pushboolean(L, has_spawn_min_temperature);
	lua_setfield(L, 2, "_fm_spawn_min_temperature_explicit");
	lua_pushboolean(L, has_spawn_max_temperature);
	lua_setfield(L, 2, "_fm_spawn_max_temperature_explicit");
	setNumberDefault("spawn_min_humidity", 0.0);
	setNumberDefault("spawn_max_humidity", 100.0);

	lua_pushvalue(L, 2);
	lua_pushstring(L, name.c_str());
	lua_setfield(L, -2, "name");
	lua_setfield(L, -2, name.c_str());
	lua_pop(L, 2); // registered_native_mobs, core
	if (ScriptApiBase::getCurrentModNameInsecure(L) == "freeminer_mobs")
		register_native_mob_birth_commands(L);
	return 0;
}

int ModApiFmMob::l_register_native_mob_flower(lua_State *L)
{
	const std::string name = luaL_checkstring(L, 1);
	if (name.empty() || name.size() > 128 || name.find(':') == std::string::npos ||
			name.find_first_not_of(
					"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:") !=
					std::string::npos)
		throw LuaError("register_native_mob_flower: expected a mod-qualified item name");

	Server *server = getServer(L);
	IWritableItemDefManager *idef = server->getWritableItemDefManager();
	if (!idef || !idef->isKnown(name))
		throw LuaError("register_native_mob_flower: unknown item '" + name + "'");

	ItemDefinition item = idef->get(name);
	if (item.name != name)
		throw LuaError(
				"register_native_mob_flower: aliases are not supported ('" + name + "')");

	NodeDefManager *ndef = nullptr;
	content_t node_id = CONTENT_IGNORE;
	if (item.type == ITEM_NODE) {
		ndef = server->getWritableNodeDefManager();
		if (!ndef || !ndef->getId(name, node_id))
			throw LuaError("register_native_mob_flower: item '" + name +
						   "' has no registered node definition");
	}

	item.groups["flower"] = 1;
	idef->registerItem(item);
	if (item.type == ITEM_NODE) {
		if (!ndef->fm_add_flower_group(node_id))
			throw LuaError(
					"register_native_mob_flower: failed to update node '" + name + "'");
	}

	// Keep the Lua-visible definitions in sync with the C++ item and node groups.
	lua_getglobal(L, "core");
	for (const char *registry_name : {"registered_items", "registered_nodes"}) {
		lua_getfield(L, -1, registry_name);
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, name.c_str());
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "groups");
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					lua_newtable(L);
					lua_pushvalue(L, -1);
					lua_setfield(L, -3, "groups");
				}
				lua_pushinteger(L, 1);
				lua_setfield(L, -2, "flower");
				lua_pop(L, 1); // groups
			}
			lua_pop(L, 1); // definition
		}
		lua_pop(L, 1); // registry
	}
	lua_pop(L, 1); // core
	return 0;
}

int ModApiFmMob::l_register_on_native_mob_death(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_death");
	if (!lua_istable(L, -1))
		throw LuaError("native mob death callback registry is unavailable");
	const std::size_t index = lua_objlen(L, -1) + 1;
	if (index > 128)
		throw LuaError("register_on_native_mob_death: callback limit of 128 reached");
	lua_newtable(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "callback");
	const std::string mod_origin = ScriptApiBase::getCurrentModNameInsecure(L);
	lua_pushlstring(L, mod_origin.data(), mod_origin.size());
	lua_setfield(L, -2, "mod_origin");
	lua_rawseti(L, -2, static_cast<int>(index));
	lua_pop(L, 2);
	return 0;
}

int ModApiFmMob::l_register_on_native_mob_deactivate(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_deactivate");
	if (!lua_istable(L, -1))
		throw LuaError("native mob deactivation callback registry is unavailable");
	const std::size_t index = lua_objlen(L, -1) + 1;
	if (index > 128)
		throw LuaError(
				"register_on_native_mob_deactivate: callback limit of 128 reached");
	lua_newtable(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "callback");
	const std::string mod_origin = ScriptApiBase::getCurrentModNameInsecure(L);
	lua_pushlstring(L, mod_origin.data(), mod_origin.size());
	lua_setfield(L, -2, "mod_origin");
	lua_rawseti(L, -2, static_cast<int>(index));
	lua_pop(L, 2);
	return 0;
}

int ModApiFmMob::l_register_on_native_mob_rightclick(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_rightclick");
	if (!lua_istable(L, -1))
		throw LuaError("native mob rightclick callback registry is unavailable");
	const std::size_t index = lua_objlen(L, -1) + 1;
	if (index > 128)
		throw LuaError(
				"register_on_native_mob_rightclick: callback limit of 128 reached");
	lua_newtable(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "callback");
	const std::string mod_origin = ScriptApiBase::getCurrentModNameInsecure(L);
	lua_pushlstring(L, mod_origin.data(), mod_origin.size());
	lua_setfield(L, -2, "mod_origin");
	lua_rawseti(L, -2, static_cast<int>(index));
	lua_pop(L, 2);
	return 0;
}

int ModApiFmMob::l_register_on_native_mob_punch(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_on_native_mob_punch");
	if (!lua_istable(L, -1))
		throw LuaError("native mob punch callback registry is unavailable");
	const std::size_t index = lua_objlen(L, -1) + 1;
	if (index > 128)
		throw LuaError("register_on_native_mob_punch: callback limit of 128 reached");
	lua_newtable(L);
	lua_pushvalue(L, 1);
	lua_setfield(L, -2, "callback");
	const std::string mod_origin = ScriptApiBase::getCurrentModNameInsecure(L);
	lua_pushlstring(L, mod_origin.data(), mod_origin.size());
	lua_setfield(L, -2, "mod_origin");
	lua_rawseti(L, -2, static_cast<int>(index));
	lua_pop(L, 2);
	return 0;
}

int ModApiFmMob::l_register_native_mob_spawn(lua_State *L)
{
	ensureNativeMobRegistrationOpen(L, "register_native_mob_spawn");
	std::string name = readParam<std::string>(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (name.size() > 128 || name.empty())
		throw LuaError("register_native_mob_spawn: invalid species name");
	if (!name.empty() && name.front() == ':')
		name.erase(name.begin());
	if (name.find(':') == std::string::npos) {
		const std::string mod = ScriptApiBase::getCurrentModNameInsecure(L);
		if (mod.empty())
			throw LuaError("register_native_mob_spawn: use a mod-qualified name");
		name = mod + ":" + name;
	}

	int nodes = 0;
	lua_getfield(L, 2, "nodes");
	if (!lua_istable(L, -1))
		throw LuaError("register_native_mob_spawn: nodes must be a list");
	nodes = lua_gettop(L);
	const size_t node_count = lua_objlen(L, nodes);
	if (node_count == 0 || node_count > 64)
		throw LuaError("register_native_mob_spawn: nodes must contain 1 to 64 names");
	for (size_t i = 1; i <= node_count; ++i) {
		lua_rawgeti(L, nodes, i);
		if (lua_type(L, -1) != LUA_TSTRING || std::string(lua_tostring(L, -1)).empty())
			throw LuaError(
					"register_native_mob_spawn: node names must be non-empty strings");
		const std::string selector = lua_tostring(L, -1);
		if (selector.rfind("group:", 0) == 0) {
			if (selector.size() == 6)
				throw LuaError(
						"register_native_mob_spawn: group selector cannot be empty");
		}
		lua_pop(L, 1);
	}

	lua_getfield(L, 2, "biomes");
	if (!lua_isnil(L, -1)) {
		if (!lua_istable(L, -1) || lua_objlen(L, -1) == 0 || lua_objlen(L, -1) > 64)
			throw LuaError(
					"register_native_mob_spawn: biomes must contain 1 to 64 names");
		const int biomes = lua_gettop(L);
		for (size_t i = 1; i <= lua_objlen(L, biomes); ++i) {
			lua_rawgeti(L, biomes, i);
			if (lua_type(L, -1) != LUA_TSTRING ||
					std::string(lua_tostring(L, -1)).empty())
				throw LuaError(
						"register_native_mob_spawn: biome names must be non-empty strings");
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, 2, "allow_missing_biome");
	if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
		throw LuaError("register_native_mob_spawn: allow_missing_biome must be boolean");
	lua_pop(L, 1);
	lua_getfield(L, 2, "prey_species");
	const bool has_prey_species = !lua_isnil(L, -1);
	if (has_prey_species) {
		if (!lua_istable(L, -1) || lua_objlen(L, -1) == 0 || lua_objlen(L, -1) > 16)
			throw LuaError(
					"register_native_mob_spawn: prey_species must contain 1 to 16 species");
		const int prey_list = lua_gettop(L);
		std::vector<std::string> seen;
		for (size_t i = 1; i <= lua_objlen(L, prey_list); ++i) {
			lua_rawgeti(L, prey_list, i);
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError("register_native_mob_spawn: prey species must be strings");
			const std::string prey = lua_tostring(L, -1);
			if (prey.empty() || prey.size() > 128 ||
					prey.find(':') == std::string::npos || prey == name ||
					std::find(seen.begin(), seen.end(), prey) != seen.end())
				throw LuaError(
						"register_native_mob_spawn: invalid prey species selector");
			seen.push_back(prey);
			lua_pop(L, 1);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_native_mobs");
			lua_pushlstring(L, prey.data(), prey.size());
			lua_gettable(L, -2);
			const bool registered = lua_istable(L, -1);
			lua_pop(L, 3);
			if (!registered)
				throw LuaError(
						"register_native_mob_spawn: unknown prey species '" + prey + "'");
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, 2, "prey_lua_entities");
	const bool has_prey_lua_entities = !lua_isnil(L, -1);
	if (has_prey_lua_entities) {
		if (!lua_istable(L, -1) || lua_objlen(L, -1) == 0 || lua_objlen(L, -1) > 16)
			throw LuaError("register_native_mob_spawn: prey_lua_entities must contain "
						   "1 to 16 entity names");
		const int prey_list = lua_gettop(L);
		std::vector<std::string> seen;
		for (size_t i = 1; i <= lua_objlen(L, prey_list); ++i) {
			lua_rawgeti(L, prey_list, i);
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError(
						"register_native_mob_spawn: Lua prey names must be strings");
			const std::string prey = lua_tostring(L, -1);
			if (prey.empty() || prey.size() > 128 ||
					prey.find(':') == std::string::npos || prey == name ||
					std::find(seen.begin(), seen.end(), prey) != seen.end())
				throw LuaError("register_native_mob_spawn: invalid Lua prey selector");
			seen.push_back(prey);
			lua_pop(L, 1);
			lua_getglobal(L, "core");
			lua_getfield(L, -1, "registered_entities");
			lua_pushlstring(L, prey.data(), prey.size());
			lua_gettable(L, -2);
			const bool registered = lua_istable(L, -1);
			lua_pop(L, 3);
			if (!registered)
				throw LuaError("register_native_mob_spawn: unknown Lua prey entity '" +
							   prey + "'");
		}
	}
	lua_pop(L, 1);

	float weight = 1.0f;
	float min_distance = 16.0f;
	float max_distance = 48.0f;
	float time_min = -1.0f;
	float time_max = -1.0f;
	int min_light = 0;
	int max_light = 15;
	int max_population = 64;
	int max_per_block = 4;
	int group_min = 1;
	int group_max = 1;
	float cooldown = 0.0f;
	int max_per_region = 0;
	int max_category_population = 0;
	int landmark_cell_size = 0;
	std::string category;
	float region_radius = 0.0f;
	bool requires_dark = false;
	bool requires_adjacent_water = false;
	bool natural_stone_patch = false;
	auto validateNumberField = [L](const char *field, bool integer) {
		lua_getfield(L, 2, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		if (lua_type(L, -1) != LUA_TNUMBER)
			throw LuaError(std::string("register_native_mob_spawn: field '") + field +
						   "' must be numeric");
		const double value = lua_tonumber(L, -1);
		if (!std::isfinite(value) ||
				(integer && (std::floor(value) != value ||
									value < std::numeric_limits<int>::min() ||
									value > std::numeric_limits<int>::max())))
			throw LuaError(std::string("register_native_mob_spawn: field '") + field +
						   "' is invalid");
		lua_pop(L, 1);
	};
	validateNumberField("weight", false);
	validateNumberField("min_player_distance", false);
	validateNumberField("max_player_distance", false);
	validateNumberField("min_light", true);
	validateNumberField("max_light", true);
	validateNumberField("max_population", true);
	validateNumberField("max_per_block", true);
	validateNumberField("group_min", true);
	validateNumberField("group_max", true);
	validateNumberField("cooldown", false);
	validateNumberField("max_per_region", true);
	validateNumberField("max_category_population", true);
	validateNumberField("region_radius", false);
	validateNumberField("landmark_cell_size", true);
	validateNumberField("height_min", true);
	validateNumberField("height_max", true);
	validateNumberField("depth_min", true);
	validateNumberField("depth_max", true);
	validateNumberField("water_depth_min", true);
	validateNumberField("water_depth_max", true);
	validateNumberField("surface_search", true);
	validateNumberField("roof_max_distance", true);
	validateNumberField("extra_headroom", true);
	validateNumberField("entrance_max_distance", true);
	validateNumberField("lava_edge_radius", true);
	validateNumberField("surface_slope_min", false);
	validateNumberField("surface_slope_max", false);
	validateNumberField("chamber_radius", true);
	validateNumberField("chamber_height", true);
	validateNumberField("prey_radius", true);
	validateNumberField("prey_min_count", true);
	validateNumberField("prey_lua_radius", true);
	validateNumberField("prey_lua_min_count", true);
	validateNumberField("progression_min_radius", false);
	validateNumberField("progression_max_radius", false);
	validateNumberField("time_min", false);
	validateNumberField("time_max", false);
	validateNumberField("region_min_band", true);
	validateNumberField("region_max_band", true);
	int region_min = 0;
	int region_max = 15;
	getintfield(L, 2, "region_min_band", region_min);
	getintfield(L, 2, "region_max_band", region_max);
	if (region_min < 0 || region_max > 15 || region_min > region_max)
		throw LuaError("register_native_mob_spawn: invalid region band range");
	float progression_min = 0.0f;
	float progression_max = fm_mob_limits::max_progression_radius_nodes;
	getfloatfield(L, 2, "progression_min_radius", progression_min);
	getfloatfield(L, 2, "progression_max_radius", progression_max);
	const float max_progression_radius = fm_mob_limits::max_progression_radius_nodes;
	if (!std::isfinite(progression_min) || !std::isfinite(progression_max) ||
			progression_min < 0.0f || progression_max > max_progression_radius ||
			progression_min > progression_max)
		throw LuaError("register_native_mob_spawn: invalid progression radius range");
	getfloatfield(L, 2, "weight", weight);
	getfloatfield(L, 2, "min_player_distance", min_distance);
	getfloatfield(L, 2, "max_player_distance", max_distance);
	getfloatfield(L, 2, "time_min", time_min);
	getfloatfield(L, 2, "time_max", time_max);
	getintfield(L, 2, "min_light", min_light);
	getintfield(L, 2, "max_light", max_light);
	getintfield(L, 2, "max_population", max_population);
	getintfield(L, 2, "max_per_block", max_per_block);
	getintfield(L, 2, "group_min", group_min);
	getintfield(L, 2, "group_max", group_max);
	getfloatfield(L, 2, "cooldown", cooldown);
	getintfield(L, 2, "max_per_region", max_per_region);
	getintfield(L, 2, "max_category_population", max_category_population);
	getintfield(L, 2, "landmark_cell_size", landmark_cell_size);
	getfloatfield(L, 2, "region_radius", region_radius);
	lua_getfield(L, 2, "surface_slope_min");
	const bool has_surface_slope_min = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "surface_slope_max");
	const bool has_surface_slope_max = !lua_isnil(L, -1);
	lua_pop(L, 1);
	float surface_slope_min = 0.0f;
	float surface_slope_max = 8.0f;
	getfloatfield(L, 2, "surface_slope_min", surface_slope_min);
	getfloatfield(L, 2, "surface_slope_max", surface_slope_max);
	if ((has_surface_slope_min || has_surface_slope_max) &&
			(!std::isfinite(surface_slope_min) || !std::isfinite(surface_slope_max) ||
					surface_slope_min < 0.0f || surface_slope_max > 8.0f ||
					surface_slope_min > surface_slope_max))
		throw LuaError("register_native_mob_spawn: invalid surface slope range");
	lua_getfield(L, 2, "category");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("register_native_mob_spawn: category must be a string");
		category = lua_tostring(L, -1);
	}
	lua_pop(L, 1);
	lua_getfield(L, 2, "requires_dark");
	if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
		throw LuaError("register_native_mob_spawn: requires_dark must be boolean");
	if (!lua_isnil(L, -1))
		requires_dark = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "requires_adjacent_water");
	if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
		throw LuaError(
				"register_native_mob_spawn: requires_adjacent_water must be boolean");
	if (!lua_isnil(L, -1))
		requires_adjacent_water = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "natural_stone_patch");
	if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
		throw LuaError("register_native_mob_spawn: natural_stone_patch must be boolean");
	if (!lua_isnil(L, -1))
		natural_stone_patch = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(weight) || weight <= 0.0f || weight > 1000000.0f ||
			!std::isfinite(min_distance) || !std::isfinite(max_distance) ||
			min_distance < 0.0f || max_distance > 256.0f || min_distance > max_distance ||
			!std::isfinite(time_min) || !std::isfinite(time_max) ||
			((time_min < 0.0f) != (time_max < 0.0f)) ||
			(time_min >= 0.0f && (time_min > 1.0f || time_max > 1.0f)) || min_light < 0 ||
			max_light > 15 || max_light < min_light || max_population < 1 ||
			max_population > 100000 || max_per_block < 1 || max_per_block > 64 ||
			group_min < 1 || group_max > 16 || group_min > group_max ||
			!std::isfinite(cooldown) || cooldown < 0.0f || cooldown > 604800.0f ||
			max_per_region < 0 || max_per_region > 100000 ||
			max_category_population < 0 || max_category_population > 100000 ||
			(category.empty() != (max_category_population == 0)) ||
			(!category.empty() &&
					(category.size() > 32 ||
							category.find_first_not_of(
									"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
									std::string::npos)) ||
			!std::isfinite(region_radius) || region_radius < 0.0f ||
			region_radius > 256.0f ||
			((max_per_region == 0) != (region_radius == 0.0f)) ||
			landmark_cell_size < 0 || landmark_cell_size > 4096 ||
			(landmark_cell_size != 0 &&
					(landmark_cell_size < 64 || landmark_cell_size % MAP_BLOCKSIZE != 0)))
		throw LuaError("register_native_mob_spawn: invalid range or population field");
	const int max_position = static_cast<int>(fm_mob_limits::max_position_nodes);
	int height_min = -max_position;
	int height_max = max_position;
	getintfield(L, 2, "height_min", height_min);
	getintfield(L, 2, "height_max", height_max);
	if (height_min > height_max || height_min < -max_position ||
			height_max > max_position)
		throw LuaError("register_native_mob_spawn: invalid height range");
	int depth_min = 0;
	int depth_max = 512;
	int surface_search = 128;
	int roof_max_distance = 0;
	int extra_headroom = 0;
	int entrance_max_distance = 0;
	int lava_edge_radius = 0;
	getintfield(L, 2, "depth_min", depth_min);
	getintfield(L, 2, "depth_max", depth_max);
	getintfield(L, 2, "surface_search", surface_search);
	getintfield(L, 2, "roof_max_distance", roof_max_distance);
	getintfield(L, 2, "extra_headroom", extra_headroom);
	getintfield(L, 2, "entrance_max_distance", entrance_max_distance);
	getintfield(L, 2, "lava_edge_radius", lava_edge_radius);
	if (depth_min < 0 || depth_max > 512 || depth_min > depth_max || surface_search < 1 ||
			surface_search > 512 ||
			(roof_max_distance != 0 &&
					(roof_max_distance < 3 || roof_max_distance > 64)) ||
			extra_headroom < 0 || extra_headroom > 16 || lava_edge_radius < 0 ||
			lava_edge_radius > 6 ||
			(entrance_max_distance != 0 &&
					(entrance_max_distance < 1 || entrance_max_distance > 24)))
		throw LuaError("register_native_mob_spawn: invalid terrain habitat range");
	int water_depth_min = 0;
	int water_depth_max = 128;
	lua_getfield(L, 2, "water_depth_min");
	const bool has_water_depth_min = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "water_depth_max");
	const bool has_water_depth_max = !lua_isnil(L, -1);
	lua_pop(L, 1);
	const bool has_water_depth = has_water_depth_min || has_water_depth_max;
	getintfield(L, 2, "water_depth_min", water_depth_min);
	getintfield(L, 2, "water_depth_max", water_depth_max);
	if (has_water_depth && (water_depth_min < 0 || water_depth_max > 128 ||
								   water_depth_min > water_depth_max))
		throw LuaError("register_native_mob_spawn: invalid water depth range");
	int chamber_radius = 0;
	int chamber_height = 0;
	lua_getfield(L, 2, "chamber_radius");
	const bool has_chamber_radius = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "chamber_height");
	const bool has_chamber_height = !lua_isnil(L, -1);
	lua_pop(L, 1);
	getintfield(L, 2, "chamber_radius", chamber_radius);
	getintfield(L, 2, "chamber_height", chamber_height);
	if (has_chamber_radius != has_chamber_height ||
			(has_chamber_radius && (chamber_radius < 1 || chamber_radius > 4 ||
										   chamber_height < 2 || chamber_height > 8)))
		throw LuaError("register_native_mob_spawn: invalid chamber clearance range");
	int prey_radius = 16;
	int prey_min_count = 1;
	lua_getfield(L, 2, "prey_radius");
	const bool has_prey_radius = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "prey_min_count");
	const bool has_prey_min_count = !lua_isnil(L, -1);
	lua_pop(L, 1);
	getintfield(L, 2, "prey_radius", prey_radius);
	getintfield(L, 2, "prey_min_count", prey_min_count);
	if ((has_prey_radius || has_prey_min_count) && !has_prey_species)
		throw LuaError("register_native_mob_spawn: prey limits require prey_species");
	if (has_prey_species && (prey_radius < 1 || prey_radius > 64 || prey_min_count < 1 ||
									prey_min_count > 128))
		throw LuaError("register_native_mob_spawn: prey limits are out of range");
	int prey_lua_radius = 16;
	int prey_lua_min_count = 1;
	lua_getfield(L, 2, "prey_lua_radius");
	const bool has_prey_lua_radius = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "prey_lua_min_count");
	const bool has_prey_lua_min_count = !lua_isnil(L, -1);
	lua_pop(L, 1);
	getintfield(L, 2, "prey_lua_radius", prey_lua_radius);
	getintfield(L, 2, "prey_lua_min_count", prey_lua_min_count);
	if ((has_prey_lua_radius || has_prey_lua_min_count) && !has_prey_lua_entities)
		throw LuaError("register_native_mob_spawn: Lua prey limits require "
					   "prey_lua_entities");
	if (has_prey_lua_entities &&
			(prey_lua_radius < 1 || prey_lua_radius > 64 || prey_lua_min_count < 1 ||
					prey_lua_min_count > 128))
		throw LuaError("register_native_mob_spawn: Lua prey limits are out of range");
	// Store the validated defaults in the Lua rule as well as the C++ definition.
	// The game scheduler reads this table directly.
	auto setNumber = [L](const char *field, lua_Number value) {
		lua_pushnumber(L, value);
		lua_setfield(L, 2, field);
	};
	setNumber("weight", weight);
	setNumber("min_player_distance", min_distance);
	setNumber("max_player_distance", max_distance);
	setNumber("time_min", time_min);
	setNumber("time_max", time_max);
	setNumber("min_light", min_light);
	setNumber("max_light", max_light);
	setNumber("max_population", max_population);
	setNumber("max_per_block", max_per_block);
	setNumber("group_min", group_min);
	setNumber("group_max", group_max);
	setNumber("cooldown", cooldown);
	setNumber("max_per_region", max_per_region);
	setNumber("max_category_population", max_category_population);
	setNumber("region_radius", region_radius);
	lua_pushlstring(L, category.data(), category.size());
	lua_setfield(L, 2, "category");
	setNumber("height_min", height_min);
	setNumber("height_max", height_max);
	setNumber("extra_headroom", extra_headroom);
	if (has_water_depth) {
		setNumber("water_depth_min", water_depth_min);
		setNumber("water_depth_max", water_depth_max);
	}
	if (has_surface_slope_min || has_surface_slope_max) {
		setNumber("surface_slope_min", surface_slope_min);
		setNumber("surface_slope_max", surface_slope_max);
	}
	if (has_chamber_radius) {
		setNumber("chamber_radius", chamber_radius);
		setNumber("chamber_height", chamber_height);
	}
	if (has_prey_species) {
		setNumber("prey_radius", prey_radius);
		setNumber("prey_min_count", prey_min_count);
	}
	if (has_prey_lua_entities) {
		setNumber("prey_lua_radius", prey_lua_radius);
		setNumber("prey_lua_min_count", prey_lua_min_count);
	}
	lua_pushboolean(L, requires_dark);
	lua_setfield(L, 2, "requires_dark");
	lua_pushboolean(L, requires_adjacent_water);
	lua_setfield(L, 2, "requires_adjacent_water");
	lua_pushboolean(L, natural_stone_patch);
	lua_setfield(L, 2, "natural_stone_patch");
	lua_pushinteger(L, landmark_cell_size);
	lua_setfield(L, 2, "landmark_cell_size");

	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "registered_native_mobs");
	const int definitions = lua_gettop(L);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, definitions);
	if (!lua_istable(L, -1))
		throw LuaError("register_native_mob_spawn: unknown species '" + name + "'");
	const int definition = lua_gettop(L);
	lua_getfield(L, core, "registered_native_mob_spawns");
	const int registered_spawns = lua_gettop(L);
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, registered_spawns);
	if (!lua_isnil(L, -1))
		throw LuaError("register_native_mob_spawn: a rule is already registered for '" +
					   name + "'");
	lua_pop(L, 1);
	if (!category.empty()) {
		lua_pushnil(L);
		while (lua_next(L, registered_spawns)) {
			lua_getfield(L, -1, "category");
			const bool same_category =
					lua_type(L, -1) == LUA_TSTRING && category == lua_tostring(L, -1);
			lua_pop(L, 1);
			if (same_category) {
				int existing_limit = 0;
				getintfield(L, -1, "max_category_population", existing_limit);
				if (existing_limit != max_category_population)
					throw LuaError("register_native_mob_spawn: category '" + category +
								   "' must use one shared population limit");
			}
			lua_pop(L, 1);
		}
	}

	// Copy fields used by C++ population limits and level diagnostics.
	lua_pushvalue(L, nodes);
	lua_setfield(L, definition, "spawn_nodes");
	lua_pushnumber(L, weight);
	lua_setfield(L, definition, "spawn_weight");
	lua_pushnumber(L, min_distance);
	lua_setfield(L, definition, "spawn_min_player_distance");
	lua_pushnumber(L, max_distance);
	lua_setfield(L, definition, "spawn_max_player_distance");
	lua_pushinteger(L, min_light);
	lua_setfield(L, definition, "spawn_min_light");
	lua_pushinteger(L, max_light);
	lua_setfield(L, definition, "spawn_max_light");
	lua_pushinteger(L, max_population);
	lua_setfield(L, definition, "spawn_max_population");
	lua_pushinteger(L, max_per_block);
	lua_setfield(L, definition, "spawn_max_per_block");
	lua_pushinteger(L, max_per_region);
	lua_setfield(L, definition, "spawn_max_per_region");
	lua_pushlstring(L, category.data(), category.size());
	lua_setfield(L, definition, "spawn_category");
	lua_pushinteger(L, max_category_population);
	lua_setfield(L, definition, "spawn_max_category_population");
	lua_pushnumber(L, region_radius);
	lua_setfield(L, definition, "spawn_region_radius");
	lua_pushboolean(L, requires_dark);
	lua_setfield(L, definition, "spawn_requires_dark");

	lua_pushlstring(L, name.data(), name.size());
	lua_pushvalue(L, 2);
	lua_settable(L, registered_spawns);
	lua_getfield(L, core, "native_mob_spawn_order");
	if (!lua_istable(L, -1))
		throw LuaError("register_native_mob_spawn: spawn registry is unavailable");
	const int order = lua_gettop(L);
	lua_pushlstring(L, name.data(), name.size());
	lua_rawseti(L, order, lua_objlen(L, order) + 1);
	return 0;
}

int ModApiFmMob::l_validate_native_mob_definitions(lua_State *L)
{
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "native_mob_registration_closed");
	if (lua_toboolean(L, -1)) {
		lua_pop(L, 2);
		return 0;
	}
	lua_pop(L, 1);

	lua_getfield(L, core, "registered_native_mobs");
	const int definitions = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, definitions)) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1))
			throw LuaError("native mob definition registry is malformed");
		const std::string name = lua_tostring(L, -2);
		validateNativeMobDefinition(L, -1, name, true);
		lua_pop(L, 1);
	}
	lua_pop(L, 1); // registered_native_mobs

	lua_getfield(L, core, "registered_native_mob_spawns");
	const int rules = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, rules)) {
		if (lua_type(L, -2) != LUA_TSTRING || !lua_istable(L, -1))
			throw LuaError("native mob spawn registry is malformed");
		const std::string name = lua_tostring(L, -2);
		lua_getfield(L, core, "registered_native_mobs");
		lua_pushlstring(L, name.data(), name.size());
		lua_rawget(L, -2);
		if (!lua_istable(L, -1))
			throw LuaError("native mob spawn rule '" + name +
						   "' has no matching mob definition");
		lua_getfield(L, -1, "_fm_spawn_min_temperature_explicit");
		const bool explicit_min_temperature = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "_fm_spawn_max_temperature_explicit");
		const bool explicit_max_temperature = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_pop(L, 2); // definition, registered_native_mobs
		if (!explicit_min_temperature || !explicit_max_temperature)
			throw LuaError("native mob spawn rule '" + name +
						   "' requires explicit ordered spawn_min_temperature and "
						   "spawn_max_temperature in its mob definition");
		lua_getfield(L, -1, "extra_headroom");
		const bool valid_extra_headroom =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1)) &&
				std::floor(lua_tonumber(L, -1)) == lua_tonumber(L, -1) &&
				lua_tonumber(L, -1) >= 0 && lua_tonumber(L, -1) <= 16;
		lua_pop(L, 1);
		if (!valid_extra_headroom)
			throw LuaError(
					"native mob spawn rule '" + name + "' has invalid extra_headroom");
		lua_getfield(L, -1, "nodes");
		if (!lua_istable(L, -1))
			throw LuaError("native mob spawn rule '" + name + "' has no node list");
		const int nodes = lua_gettop(L);
		for (size_t i = 1, count = lua_objlen(L, nodes); i <= count; ++i) {
			lua_rawgeti(L, nodes, i);
			const std::string selector =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : std::string();
			lua_pop(L, 1);
			if (selector.empty())
				throw LuaError("native mob spawn rule '" + name +
							   "' contains an invalid node selector");
			if (selector.rfind("group:", 0) == 0)
				continue;
			content_t content;
			if (!getGameDef(L)->ndef()->getId(selector, content))
				throw LuaError("native mob spawn rule '" + name +
							   "' references unknown node '" + selector + "'");
		}
		lua_pop(L, 1); // nodes
		lua_getfield(L, -1, "requires_adjacent_water");
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
			throw LuaError("native mob spawn rule '" + name +
						   "' has invalid requires_adjacent_water");
		lua_pop(L, 1);
		lua_pop(L, 1); // rule
	}
	lua_pop(L, 1); // registered_native_mob_spawns
	lua_pushboolean(L, true);
	lua_setfield(L, core, "native_mob_registration_closed");
	lua_pop(L, 1); // core
	return 0;
}
