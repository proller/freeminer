// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iomanip>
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
#include "remoteplayer.h"
#include "server/fm_mob_sao.h"
#include "server/player_sao.h"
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
bool validBrainSettingPrefix(std::string_view prefix)
{
	return !prefix.empty() && prefix.size() <= 64 &&
		   prefix.find_first_not_of(
				   "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
				   std::string_view::npos;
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

void readMobLevelFields(lua_State *L, int definition_table, FmMobDefinition *definition)
{
	getintfield(L, definition_table, "spawn_min_level", definition->spawn_min_level);
	getintfield(L, definition_table, "spawn_max_level", definition->spawn_max_level);
	getintfield(
			L, definition_table, "spawn_level_spread", definition->spawn_level_spread);
	getintfield(
			L, definition_table, "spawn_level_octaves", definition->spawn_level_octaves);
	getfloatfield(L, definition_table, "spawn_level_persistence",
			definition->spawn_level_persistence);
	lua_getfield(L, definition_table, "spawn_level_salt");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TNUMBER)
			throw LuaError("Native mob spawn_level_salt must be numeric");
		const lua_Number salt = lua_tonumber(L, -1);
		if (!std::isfinite(salt) || salt < 0.0 || salt > 9007199254740991.0 ||
				std::floor(salt) != salt)
			throw LuaError(
					"Native mob spawn_level_salt must be an exact non-negative integer");
		definition->spawn_level_salt = static_cast<std::uint64_t>(salt);
	}
	lua_pop(L, 1);
}
}

int ModApiFmMob::l_native_mob_configure_brain(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	size_t prefix_length = 0;
	const char *prefix_text = luaL_checklstring(L, 2, &prefix_length);
	const std::string_view prefix(prefix_text, prefix_length);
	if (!validBrainSettingPrefix(prefix))
		throw LuaError("Native mob brain setting prefix is invalid");
	auto setting_key = [&](const char *suffix) {
		return std::string(prefix) + "_brain_" + suffix;
	};
	std::string mode = "rules";
	std::string schema = "fmb1";
	std::string model;
	bool inherit = false;
	std::string mutation_setting = "0";
	if (g_settings) {
		g_settings->getNoEx(setting_key("mode"), mode);
		g_settings->getNoEx(setting_key("schema"), schema);
		g_settings->getNoEx(setting_key("model"), model);
		g_settings->getBoolNoEx(setting_key("inherit"), inherit);
		g_settings->getNoEx(setting_key("mutation_chance"), mutation_setting);
	}
	char *end = nullptr;
	const double parsed_mutation = std::strtod(mutation_setting.c_str(), &end);
	int mutation_chance = 0;
	if (end != mutation_setting.c_str()) {
		while (*end && std::isspace(static_cast<unsigned char>(*end)))
			++end;
	}
	if (end != mutation_setting.c_str() &&
			end == mutation_setting.c_str() + mutation_setting.size() &&
			(!std::isfinite(parsed_mutation) || parsed_mutation < 0 ||
					parsed_mutation > 1000 ||
					std::floor(parsed_mutation) != parsed_mutation)) {
		warningstream << "[freeminer_mobs] invalid " << setting_key("mutation_chance")
					  << "; using 0" << std::endl;
	} else if (end != mutation_setting.c_str() &&
			   end == mutation_setting.c_str() + mutation_setting.size()) {
		mutation_chance = static_cast<int>(parsed_mutation);
	}
	if (mode != "rules" && mode != "shadow" && mode != "active") {
		warningstream << "[freeminer_mobs] invalid " << setting_key("mode")
					  << "; using rules" << std::endl;
		mode = "rules";
	}
	if (schema != "fmb1" && schema != "fmb2" && schema != "fmb3") {
		warningstream << "[freeminer_mobs] invalid " << setting_key("schema")
					  << "; using fmb1" << std::endl;
		schema = "fmb1";
	}
	if ((schema == "fmb2" || schema == "fmb3") && inherit) {
		warningstream << "[freeminer_mobs] " << setting_key("inherit")
					  << " is not supported with " << schema << "; using FMB1"
					  << std::endl;
		schema = "fmb1";
	}
	const bool invalid_model = model.empty() || model.size() > 128 ||
							   model.find('\0') != std::string::npos ||
							   model.find('/') != std::string::npos ||
							   model.find('\\') != std::string::npos || model == "." ||
							   model == "..";
	if ((mode != "rules" || inherit) && invalid_model) {
		warningstream << "[freeminer_mobs] missing or invalid " << setting_key("model")
					  << "; using rules" << std::endl;
		mode = "rules";
		inherit = false;
		mutation_chance = 0;
	}
	if (!inherit && mutation_chance > 0) {
		warningstream << "[freeminer_mobs] " << setting_key("mutation_chance")
					  << " needs inheritance; using 0" << std::endl;
		mutation_chance = 0;
	}
	lua_pushlstring(L, mode.data(), mode.size());
	lua_setfield(L, 1, "brain_mode");
	lua_pushlstring(L, schema.data(), schema.size());
	lua_setfield(L, 1, "brain_schema");
	const std::string_view selected_model =
			(mode != "rules" || inherit) ? std::string_view(model) : std::string_view{};
	lua_pushlstring(L, selected_model.data(), selected_model.size());
	lua_setfield(L, 1, "brain_model");
	lua_pushboolean(L, inherit);
	lua_setfield(L, 1, "brain_inherit");
	lua_pushinteger(L, mutation_chance);
	lua_setfield(L, 1, "brain_mutation_chance");
	lua_pushvalue(L, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_cycle_limits(lua_State *L)
{
	const int attempts =
			g_settings ? std::clamp(g_settings->getS32("fm_mob_spawn_attempts_per_cycle"),
								 1, 16)
					   : 3;
	const int probes =
			g_settings ? std::clamp(g_settings->getS32("fm_mob_spawn_probes_per_cycle"),
								 8, 512)
					   : 64;
	const int blocks = std::clamp(attempts * 64, 128, 1024);
	lua_pushinteger(L, attempts);
	lua_pushinteger(L, probes);
	lua_pushinteger(L, blocks);
	return 3;
}

int ModApiFmMob::l_get_native_mob_player_positions(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	lua_newtable(L);
	if (!env)
		return 1;
	const auto players = env->getPlayers();
	int index = 0;
	for (RemotePlayer *player : players) {
		PlayerSAO *sao = player ? player->getPlayerSAO() : nullptr;
		if (!sao || sao->isGone())
			continue;
		const v3opos_t position = sao->getBasePosition();
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, position.X / BS);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, position.Y / BS);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, position.Z / BS);
		lua_setfield(L, -2, "z");
		lua_rawseti(L, -2, ++index);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_forage(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	const int nodes = lua_gettop(L);
	lua_getfield(L, -2, "registered_items");
	const int items = lua_gettop(L);
	const auto exists = [L](int table, const std::string &name) {
		lua_getfield(L, table, name.c_str());
		const bool found = lua_istable(L, -1);
		lua_pop(L, 1);
		return found;
	};
	const auto has_node = [&](const std::string &name) { return exists(nodes, name); };
	lua_newtable(L);
	const int result = lua_gettop(L);
	const auto array = [&](const char *field,
							   std::initializer_list<const char *> values) {
		lua_newtable(L);
		for (const char *value : values) {
			lua_pushstring(L, value);
			lua_rawseti(L, -2, lua_objlen(L, -2) + 1);
		}
		lua_pushvalue(L, -1);
		lua_setfield(L, result, field);
		return lua_gettop(L);
	};
	const auto append = [L](int table, const std::string &name) {
		lua_pushlstring(L, name.data(), name.size());
		lua_rawseti(L, table, lua_objlen(L, table) + 1);
	};
	const int rat = array("rat_food_items", {"group:food"});
	const int bird = array("bird_food_items", {"group:seed", "group:flower"});
	const int wolf = array("wolf_food_items", {"group:food_meat_raw", "group:food_meat"});
	const int grazer = array("grazer_food_items", {"group:food", "group:flower"});
	if (exists(items, "default:apple")) {
		append(rat, "default:apple");
		append(bird, "default:apple");
	}
	const int fish = array("fish_food_nodes", {"group:flower"});
	const int fish_regrowth = array("fish_food_regrowth", {});
	const int cow = array("cow_food_nodes",
			{"group:mob_forage", "group:mob_cactus", "group:flower", "group:leaves"});
	const int cow_regrowth = array("cow_food_regrowth", {});
	const int top_only = array("cow_food_top_only", {"group:mob_cactus"});
	const auto regrowth = [L](int table, const std::string &source,
								  const std::string &target) {
		lua_pushlstring(L, target.data(), target.size());
		lua_setfield(L, table, source.c_str());
	};
	for (const char *name : {"default:sand_with_kelp", "marinara:sand_with_kelp",
				 "marinara:sand_with_seagrass", "marinara:sand_with_seagrass2"}) {
		if (has_node(name) && has_node("default:sand")) {
			append(fish, name);
			regrowth(fish_regrowth, name, "default:sand");
		}
	}
	lua_pushnil(L);
	while (lua_next(L, nodes)) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1) &&
				lua_objlen(L, fish) < 65) {
			const std::string name = lua_tostring(L, -2);
			lua_getfield(L, -1, "groups");
			bool forage = false;
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "mob_aquatic_forage");
				forage = lua_tonumber(L, -1) > 0;
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
			lua_getfield(L, -1, "fm_mob_regrowth");
			if (forage && lua_type(L, -1) == LUA_TSTRING) {
				const std::string replacement = lua_tostring(L, -1);
				lua_getfield(L, fish_regrowth, name.c_str());
				const bool missing = lua_isnil(L, -1);
				lua_pop(L, 1);
				if (missing && has_node(replacement)) {
					append(fish, name);
					regrowth(fish_regrowth, name, replacement);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	for (const char *name : {"default:leaves", "default:jungleleaves",
				 "default:pine_needles", "default:acacia_leaves", "default:aspen_leaves",
				 "default:bush_leaves", "default:blueberry_bush_leaves",
				 "default:blueberry_bush_leaves_with_berries",
				 "default:acacia_bush_leaves"}) {
		if (has_node(name))
			append(cow, name);
	}
	for (const char *prefix : {"default:grass_", "default:dry_grass_"}) {
		for (int i = 1; i <= 5; ++i) {
			const std::string source = prefix + std::to_string(i);
			if (!has_node(source))
				continue;
			append(cow, source);
			const std::string target = std::string(prefix) + "1";
			if (i > 1 && has_node(target))
				regrowth(cow_regrowth, source, target);
		}
	}
	if (has_node("default:cactus")) {
		append(cow, "default:cactus");
		append(top_only, "default:cactus");
	}
	for (const auto &[source, target] :
			{std::pair{"default:dirt_with_grass", "default:dirt"},
					std::pair{"default:dirt_with_dry_grass", "default:dirt"},
					std::pair{"default:dry_dirt_with_dry_grass", "default:dry_dirt"}}) {
		if (has_node(source) && has_node(target)) {
			append(cow, source);
			regrowth(cow_regrowth, source, target);
		}
	}
	lua_pushvalue(L, result);
	return 1;
}

int ModApiFmMob::l_register_native_mob_items(lua_State *L)
{
	luaL_checkstack(L, 12, "native mob item registration stack");
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "register_craftitem");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "craft item registration is unavailable");
	const int register_item = lua_gettop(L);
	lua_getfield(L, core, "registered_nodes");
	lua_getfield(L, -1, "default:stone");
	const bool has_default_game = lua_istable(L, -1);
	lua_pop(L, 2);
	const std::string texture =
			has_default_game ? "default_dirt.png" : "unknown_object.png";
	struct ItemDefinition
	{
		const char *name;
		const char *description;
		const char *colorize;
		const char *group;
		int hp;
	};
	static const ItemDefinition items[] = {
			{":freeminer_mobs:raw_beef", "Raw Beef", "#9b3030:150", "food_meat_raw", 3},
			{":freeminer_mobs:raw_mutton", "Raw Mutton", "#8c3939:150", "food_meat_raw",
					3},
			{":freeminer_mobs:raw_fish", "Raw Fish", "#8098a0:150", "food_meat_raw", 2},
			{":freeminer_mobs:raw_insect", "Raw Insect", "#a66a35:170", "food_insect_raw",
					1},
	};
	for (const ItemDefinition &item : items) {
		lua_pushvalue(L, register_item);
		lua_pushstring(L, item.name);
		lua_createtable(L, 0, 4);
		lua_pushstring(L, item.description);
		lua_setfield(L, -2, "description");
		const std::string image = texture + "^[colorize:" + item.colorize;
		lua_pushlstring(L, image.data(), image.size());
		lua_setfield(L, -2, "inventory_image");
		lua_createtable(L, 0, 1);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, item.group);
		lua_setfield(L, -2, "groups");
		lua_getfield(L, core, "item_eat");
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "food item use handler is unavailable");
		lua_pushinteger(L, item.hp);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return lua_error(L);
		lua_setfield(L, -2, "on_use");
		if (lua_pcall(L, 2, 0, 0) != 0)
			return lua_error(L);
	}
	lua_pushvalue(L, register_item);
	lua_pushliteral(L, ":freeminer_mobs:ambient_meal");
	lua_createtable(L, 0, 3);
	lua_pushliteral(L, "Ambient Citizen Meal");
	lua_setfield(L, -2, "description");
	lua_pushlstring(L, texture.data(), texture.size());
	lua_setfield(L, -2, "inventory_image");
	lua_createtable(L, 0, 2);
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "not_in_creative_inventory");
	lua_pushinteger(L, 1);
	lua_setfield(L, -2, "fm_ambient_meal");
	lua_setfield(L, -2, "groups");
	if (lua_pcall(L, 2, 0, 0) != 0)
		return lua_error(L);
	return 0;
}

int ModApiFmMob::l_get_native_mob_level_sample(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t pos = checkOposPos(L, 1);
	if (!std::isfinite(pos.X) || !std::isfinite(pos.Y) || !std::isfinite(pos.Z) ||
			std::abs(pos.X) > fm_mob_limits::max_position_world ||
			std::abs(pos.Y) > fm_mob_limits::max_position_world ||
			std::abs(pos.Z) > fm_mob_limits::max_position_world) {
		lua_pushnil(L);
		return 1;
	}
	std::string name = readParam<std::string>(L, 2);
	if (!name.empty() && name.front() == ':')
		name.erase(name.begin());
	if (name.find(':') == std::string::npos) {
		const std::string mod = ScriptApiBase::getCurrentModNameInsecure(L);
		if (mod.empty()) {
			lua_pushnil(L);
			return 1;
		}
		name = mod + ":" + name;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_native_mobs");
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	FmMobDefinition definition;
	readMobLevelFields(L, lua_gettop(L), &definition);
	if (definition.spawn_min_level < 0 ||
			definition.spawn_max_level < definition.spawn_min_level ||
			definition.spawn_max_level > 65535 || definition.spawn_level_spread < 1 ||
			definition.spawn_level_spread > 10000000 ||
			definition.spawn_level_octaves < 1 || definition.spawn_level_octaves > 8 ||
			!std::isfinite(definition.spawn_level_persistence) ||
			definition.spawn_level_persistence < 0.0f ||
			definition.spawn_level_persistence > 1.0f)
		throw LuaError(
				"get_native_mob_level_sample: invalid level settings for '" + name + "'");
	const v3pos_t node_pos = oposToPos(pos, BS);
	const u64 seed = env->getServerMap().getSeed();
	const float field = fm_mob_sample_level_field(seed, name, definition, node_pos);
	const u16 level = fm_mob_sample_level(seed, name, definition, node_pos);
	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_pushnumber(L, field);
	lua_setfield(L, result, "field");
	lua_pushinteger(L, level);
	lua_setfield(L, result, "level");
	pushFloatPos(L, pos);
	lua_setfield(L, result, "position");
	return 1;
}

int ModApiFmMob::l_chatcommand_native_mob_level(lua_State *L)
{
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "get_player_by_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Player is not online");
		return 2;
	}
	const int player = lua_gettop(L);
	std::string name = luaL_optstring(L, 2, "");
	const auto first = name.find_first_not_of(" \t\r\n");
	if (first == std::string::npos)
		name = "freeminer:rat";
	else {
		name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
		if (name.find(':') == std::string::npos)
			name = "freeminer:" + name;
	}
	lua_pushcfunction(L, l_get_native_mob_level_sample);
	lua_getfield(L, player, "get_pos");
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	lua_pushlstring(L, name.data(), name.size());
	lua_call(L, 2, 1);
	if (lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		const std::string message = "Unknown native mob '" + name + "'";
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	}
	const int sample = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_level_report);
	lua_createtable(L, 0, 5);
	lua_pushlstring(L, name.data(), name.size());
	lua_setfield(L, -2, "name");
	for (const char *field : {"position", "level"}) {
		lua_getfield(L, sample, field);
		lua_setfield(L, -2, field);
	}
	for (const auto &[registry, field] :
			{std::pair{"registered_native_mobs", "definition"},
					std::pair{"registered_native_mob_spawns", "spawn_rule"}}) {
		lua_getfield(L, core, registry);
		lua_pushlstring(L, name.data(), name.size());
		lua_gettable(L, -2);
		lua_remove(L, -2);
		lua_setfield(L, -2, field);
	}
	lua_call(L, 1, 1);
	lua_pushboolean(L, true);
	lua_insert(L, -2);
	return 2;
}

int ModApiFmMob::l_native_mob_level_report(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto field = [L](const char *name, const char *fallback) {
		lua_getfield(L, 1, name);
		std::string value = lua_isstring(L, -1) ? lua_tostring(L, -1) : fallback;
		lua_pop(L, 1);
		return value;
	};
	lua_getfield(L, 1, "spawn_rule");
	const int rule = lua_gettop(L);
	const auto rule_field = [L, rule](const char *name, const char *fallback) {
		if (!lua_istable(L, rule))
			return std::string(fallback);
		lua_getfield(L, rule, name);
		std::string value = lua_isstring(L, -1) ? lua_tostring(L, -1) : fallback;
		lua_pop(L, 1);
		return value;
	};
	const bool has_rule = lua_istable(L, rule);
	const std::string radius_gate =
			has_rule ? rule_field("progression_min_radius", "-") + ":" +
							   rule_field("progression_max_radius", "+")
					 : "none";
	const std::string band_gate = has_rule ? rule_field("region_min_band", "-") + ":" +
													 rule_field("region_max_band", "15")
										   : "none";
	bool disabled = false;
	if (has_rule) {
		lua_getfield(L, rule, "enabled");
		disabled = lua_isboolean(L, -1) && !lua_toboolean(L, -1);
		lua_pop(L, 1);
	}
	lua_getfield(L, 1, "definition");
	const int definition = lua_gettop(L);
	const auto number = [L, definition](const char *name, double fallback) {
		if (!lua_istable(L, definition))
			return fallback;
		lua_getfield(L, definition, name);
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : fallback;
		lua_pop(L, 1);
		return value;
	};
	std::ostringstream level_gate, temperature_gate, humidity_gate;
	level_gate << number("spawn_min_level", 0) << ':' << number("spawn_max_level", 15);
	temperature_gate << std::fixed << std::setprecision(1)
					 << number("spawn_min_temperature", -32768) << ':'
					 << number("spawn_max_temperature", 32767);
	humidity_gate << std::fixed << std::setprecision(1) << number("spawn_min_humidity", 0)
				  << ':' << number("spawn_max_humidity", 100);
	double center_x = 0, center_z = 0, width = 2048;
	g_settings->getFloatNoEx("fm_mob_progression_center_x", center_x);
	g_settings->getFloatNoEx("fm_mob_progression_center_z", center_z);
	g_settings->getFloatNoEx("fm_mob_progression_band_width", width);
	if (!std::isfinite(center_x) || !std::isfinite(center_z) || !std::isfinite(width) ||
			width < 1)
		return luaL_error(L, "invalid mob progression settings");
	lua_getfield(L, 1, "position");
	const v3opos_t position = check_v3o(L, -1);
	lua_pop(L, 1);
	const auto sample = [L](lua_CFunction function, bool decimal_value) {
		lua_pushcfunction(L, function);
		lua_getfield(L, 1, "position");
		lua_call(L, 1, 1);
		std::ostringstream value;
		if (decimal_value && lua_type(L, -1) == LUA_TNUMBER)
			value << std::fixed << std::setprecision(1) << lua_tonumber(L, -1);
		else if (!decimal_value && lua_type(L, -1) == LUA_TSTRING)
			value << lua_tostring(L, -1);
		else
			value << "unavailable";
		lua_pop(L, 1);
		return value.str();
	};
	const std::string biome = sample(l_native_mob_spawn_biome_name, false);
	const std::string heat = sample(l_get_native_mob_heat, true);
	const std::string humidity = sample(l_get_native_mob_humidity, true);
	const v3pos_t node_position(static_cast<pos_t>(std::floor(position.X)),
			static_cast<pos_t>(std::floor(position.Y)),
			static_cast<pos_t>(std::floor(position.Z)));
	lua_pushcfunction(L, l_native_mob_spawn_surface_depth);
	push_v3pos(L, node_position);
	lua_pushinteger(L, 128);
	lua_pushinteger(L, node_position.Y);
	lua_call(L, 3, 1);
	const std::string depth = lua_isnumber(L, -1) ? lua_tostring(L, -1) : "unavailable";
	lua_pop(L, 1);
	const double distance = std::hypot(position.X - center_x, position.Z - center_z);
	std::ostringstream progression;
	progression << std::fixed << std::setprecision(1) << distance;
	const double band = std::min(15.0, std::floor(distance / width));
	std::ostringstream out;
	out << field("name", "unknown") << " at " << node_position.X << ',' << node_position.Y
		<< ',' << node_position.Z << " level=" << field("level", "0") << '/'
		<< level_gate.str() << " progression=" << progression.str()
		<< " center=" << std::fixed << std::setprecision(0) << center_x << ',' << center_z
		<< " band=" << band << '/' << band_gate << " radius_gate=" << radius_gate
		<< " rule=" << (has_rule ? (disabled ? "disabled" : "enabled") : "none")
		<< " biome=" << biome << " heat=" << heat << '/' << temperature_gate.str()
		<< " humidity=" << humidity << '/' << humidity_gate.str() << " depth=" << depth;
	const std::string message = out.str();
	lua_pushlstring(L, message.data(), message.size());
	return 1;
}

int ModApiFmMob::l_get_native_mob_birth_journal_status(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) ||
			std::abs(position.X) > fm_mob_limits::max_position_world ||
			std::abs(position.Y) > fm_mob_limits::max_position_world ||
			std::abs(position.Z) > fm_mob_limits::max_position_world) {
		lua_pushnil(L);
		return 1;
	}
	const v3bpos_t block_pos = nodeBlockPosition(oposToPos(position, BS));
	MapBlock *block = env->getServerMap().getBlockNoCreateNoEx(
			v3pos_t(block_pos.X, block_pos.Y, block_pos.Z));
	if (!block) {
		lua_pushnil(L);
		return 1;
	}
	const std::string raw = block->getStoredStaticData();
	FmMobBirthJournal journal;
	const bool valid = fm_mob_birth_journal::decode(raw, &journal);
	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_pushboolean(L, valid);
	lua_setfield(L, result, "valid");
	lua_pushboolean(L, valid && journal.recognized);
	lua_setfield(L, result, "recognized");
	lua_pushinteger(L, static_cast<lua_Integer>(raw.size()));
	lua_setfield(L, result, "bytes");
	lua_pushinteger(L, static_cast<lua_Integer>(valid ? journal.entries.size() : 0));
	lua_setfield(L, result, "pending_births");
	lua_createtable(L, static_cast<int>(valid ? journal.entries.size() : 0), 0);
	int index = 1;
	if (valid && journal.recognized) {
		for (const auto &entry : journal.entries) {
			lua_newtable(L);
			const int item = lua_gettop(L);
			const std::string birth_id = std::to_string(entry.birth_id);
			lua_pushlstring(L, birth_id.data(), birth_id.size());
			lua_setfield(L, item, "birth_id");
			lua_pushlstring(L, entry.species.data(), entry.species.size());
			lua_setfield(L, item, "species");
			lua_pushinteger(L, entry.parent_count);
			lua_setfield(L, item, "parent_count");
			const char *phase =
					entry.phase == FmMobBirthJournalEntry::Phase::Prepared	? "prepared"
					: entry.phase == FmMobBirthJournalEntry::Phase::Waiting ? "waiting"
					: entry.phase == FmMobBirthJournalEntry::Phase::Completed
							? "completed"
							: "cancelling";
			lua_pushstring(L, phase);
			lua_setfield(L, item, "phase");
			lua_rawseti(L, -2, index++);
		}
	}
	lua_setfield(L, result, "births");
	lua_pushinteger(L, block_pos.X);
	lua_setfield(L, result, "block_x");
	lua_pushinteger(L, block_pos.Y);
	lua_setfield(L, result, "block_y");
	lua_pushinteger(L, block_pos.Z);
	lua_setfield(L, result, "block_z");
	return 1;
}

int ModApiFmMob::l_retry_native_mob_birth_journal(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t position = checkOposPos(L, 1);
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z) ||
			std::abs(position.X) > fm_mob_limits::max_position_world ||
			std::abs(position.Y) > fm_mob_limits::max_position_world ||
			std::abs(position.Z) > fm_mob_limits::max_position_world) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3bpos_t block_pos = nodeBlockPosition(oposToPos(position, BS));
	lua_pushboolean(L, env->getMobEnvironment().requestMobBirthReplay(block_pos));
	return 1;
}

namespace
{
bool parseBirthJournalNodePosition(lua_State *L, v3pos_t *position)
{
	if (lua_type(L, 2) != LUA_TSTRING)
		return false;
	std::istringstream input(lua_tostring(L, 2));
	std::array<std::string, 3> fields;
	std::string extra;
	if (!(input >> fields[0] >> fields[1] >> fields[2]) || input >> extra)
		return false;
	std::array<pos_t, 3> values{};
	for (std::size_t i = 0; i < fields.size(); ++i) {
		const std::string &field = fields[i];
		if (field.empty() || field == "-" ||
				(field.front() == '+' ||
						field.find_first_not_of("-0123456789") != std::string::npos) ||
				(field.front() == '-' && field.find('-', 1) != std::string::npos))
			return false;
		std::int64_t value = 0;
		const auto result =
				std::from_chars(field.data(), field.data() + field.size(), value);
		if (result.ec != std::errc{} || result.ptr != field.data() + field.size() ||
				std::abs(static_cast<double>(value)) >
						fm_mob_limits::max_position_nodes ||
				value < std::numeric_limits<pos_t>::min() ||
				value > std::numeric_limits<pos_t>::max())
			return false;
		values[i] = static_cast<pos_t>(value);
	}
	*position = v3pos_t(values[0], values[1], values[2]);
	return true;
}

void pushBirthCommandResult(lua_State *L, bool success, const std::string &message)
{
	lua_pushboolean(L, success);
	lua_pushlstring(L, message.data(), message.size());
}

void registerBirthChatCommand(lua_State *L, const char *name, const char *params,
		const char *description, lua_CFunction callback)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_chatcommand");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		throw LuaError("native mob birth commands require core.register_chatcommand");
	}
	lua_pushstring(L, name);
	lua_createtable(L, 0, 4);
	lua_pushstring(L, params);
	lua_setfield(L, -2, "params");
	lua_pushstring(L, description);
	lua_setfield(L, -2, "description");
	lua_createtable(L, 0, 1);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushcfunction(L, callback);
	lua_setfield(L, -2, "func");
	if (lua_pcall(L, 2, 0, 0) != 0) {
		const char *error = lua_tostring(L, -1);
		const std::string message = error ? error : "chat command registration failed";
		lua_settop(L, base);
		throw LuaError(message);
	}
	lua_settop(L, base);
}
} // namespace

int ModApiFmMob::l_chatcommand_native_mob_birth_journal(lua_State *L)
{
	v3pos_t position;
	if (!parseBirthJournalNodePosition(L, &position)) {
		pushBirthCommandResult(
				L, false, "Usage: /mob_birth_journal <node_x> <node_y> <node_z>");
		return 2;
	}
	lua_settop(L, 0);
	push_v3pos(L, position);
	l_get_native_mob_birth_journal_status(L);
	if (lua_isnil(L, -1)) {
		pushBirthCommandResult(L, false, "The target mapblock is not loaded");
		return 2;
	}
	const int status = lua_gettop(L);
	lua_getfield(L, status, "valid");
	const bool valid = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, status, "block_x");
	const lua_Integer block_x = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, status, "block_y");
	const lua_Integer block_y = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, status, "block_z");
	const lua_Integer block_z = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, status, "bytes");
	const lua_Integer bytes = lua_tointeger(L, -1);
	lua_pop(L, 1);
	if (!valid) {
		std::ostringstream message;
		message << "Birth journal is unreadable and preserved (block " << block_x << ','
				<< block_y << ',' << block_z << "; " << bytes
				<< " bytes); inspect server log";
		pushBirthCommandResult(L, false, message.str());
		return 2;
	}
	lua_getfield(L, status, "recognized");
	const bool recognized = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, status, "births");
	const int births = lua_gettop(L);
	const std::size_t birth_count = lua_istable(L, births) ? lua_objlen(L, births) : 0;
	if (!recognized || birth_count == 0) {
		std::ostringstream message;
		message << "No pending native mob births in block " << block_x << ',' << block_y
				<< ',' << block_z;
		pushBirthCommandResult(L, true, message.str());
		return 2;
	}
	std::ostringstream entries;
	for (std::size_t i = 1; i <= birth_count; ++i) {
		lua_rawgeti(L, births, static_cast<lua_Integer>(i));
		const int birth = lua_gettop(L);
		if (i > 1)
			entries << "; ";
		lua_getfield(L, birth, "birth_id");
		entries << (lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?");
		lua_pop(L, 1);
		lua_getfield(L, birth, "species");
		entries << ' ' << (lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?");
		lua_pop(L, 1);
		lua_getfield(L, birth, "phase");
		entries << " phase="
				<< (lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "?");
		lua_pop(L, 1);
		lua_getfield(L, birth, "parent_count");
		entries << " parents=" << lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_pop(L, 1);
	}
	std::ostringstream message;
	message << "Birth journal block " << block_x << ',' << block_y << ',' << block_z
			<< " (" << bytes << " bytes): " << entries.str();
	pushBirthCommandResult(L, true, message.str());
	return 2;
}

int ModApiFmMob::l_chatcommand_native_mob_birth_replay(lua_State *L)
{
	v3pos_t position;
	if (!parseBirthJournalNodePosition(L, &position)) {
		pushBirthCommandResult(
				L, false, "Usage: /mob_birth_replay <node_x> <node_y> <node_z>");
		return 2;
	}
	lua_settop(L, 0);
	push_v3pos(L, position);
	l_retry_native_mob_birth_journal(L);
	const bool queued = lua_toboolean(L, -1);
	pushBirthCommandResult(L, queued,
			queued ? "Native mob birth replay queued; journal data is retained until commits finish"
				   : "No valid pending native mob birth journal in an active block");
	return 2;
}

void ModApiFmMob::register_native_mob_birth_commands(lua_State *L)
{
	static char registry_key;
	lua_pushlightuserdata(L, &registry_key);
	lua_rawget(L, LUA_REGISTRYINDEX);
	const bool already_registered = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (already_registered)
		return;
	registerBirthChatCommand(L, "mob_spawn", "[species] [count]",
			"Spawn native mobs in front of you (count defaults to 1, maximum 100)",
			l_chatcommand_native_mob_spawn);
	registerBirthChatCommand(L, "mob_level", "[species]",
			"Inspect native mob habitat and spawn progression here",
			l_chatcommand_native_mob_level);
	registerBirthChatCommand(L, "mob_birth_journal", "<node_x> <node_y> <node_z>",
			"Inspect a loaded block's native mob birth journal",
			l_chatcommand_native_mob_birth_journal);
	registerBirthChatCommand(L, "mob_birth_replay", "<node_x> <node_y> <node_z>",
			"Queue recovery of valid native mob births in a loaded block",
			l_chatcommand_native_mob_birth_replay);
	lua_pushlightuserdata(L, &registry_key);
	lua_pushboolean(L, true);
	lua_rawset(L, LUA_REGISTRYINDEX);
}

int ModApiFmMob::l_can_feed_native_mob(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	const ItemStack food = read_item(L, 2, getGameDef(L)->idef());
	lua_pushboolean(
			L, mob && mob->canFeedFoodItem(food) && nativeMobAcceptsStack(mob, food));
	return 1;
}

int ModApiFmMob::l_feed_native_mob(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	const ItemStack food = read_item(L, 2, getGameDef(L)->idef());
	const bool fed = mob && mob->canFeedFoodItem(food) &&
					 nativeMobAcceptsStack(mob, food) && mob->feedFoodItem(food);
	lua_pushboolean(L, fed);
	return 1;
}

int ModApiFmMob::l_feed_native_mob_once(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	const ItemStack food = read_item(L, 2, getGameDef(L)->idef());
	const std::string receipt_id = readParam<std::string>(L, 3);
	const bool fed = mob && !mob->isGone() && receipt_id.size() <= 128 &&
					 (mob->hasFoodReceipt(receipt_id)
									 ? mob->feedFoodItemOnce(food, receipt_id)
									 : (mob->canFeedFoodItem(food) &&
											   nativeMobAcceptsStack(mob, food) &&
											   mob->feedFoodItemOnce(food, receipt_id)));
	lua_pushboolean(L, fed);
	return 1;
}

int ModApiFmMob::l_set_native_mob_stat(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checktype(L, 2, LUA_TSTRING);
	const std::string id = lua_tostring(L, 2);
	const lua_Number value = luaL_checknumber(L, 3);
	if (!std::isfinite(value))
		throw LuaError("set_native_mob_stat: value must be finite");
	lua_pushboolean(L, mob->setStat(id, static_cast<float>(value)));
	return 1;
}

int ModApiFmMob::l_dispatch_native_mob_recovery_command(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_replace(L, 1);
	if (lua_tointeger(L, lua_upvalueindex(2)) == 2)
		return l_native_mob_spawn_storage_command(L);
	return lua_tointeger(L, lua_upvalueindex(2)) == 1
				   ? l_native_mob_spawn_storage_recover_markers(L)
				   : l_native_mob_spawn_storage_recover_cooldowns(L);
}

int ModApiFmMob::l_register_native_mob_recovery_commands(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TUSERDATA);
	for (int markers = 0; markers <= 2; ++markers) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_chatcommand");
		lua_remove(L, -2);
		lua_pushstring(L, markers == 2 ? "mob_natural_spawning"
						  : markers	   ? "mob_spawn_markers_recover"
									   : "mob_spawn_cooldowns_recover");
		lua_createtable(L, 0, 4);
		lua_pushstring(L, markers == 2 ? "enable|disable|status|default" : "quarantine");
		lua_setfield(L, -2, "params");
		lua_pushstring(L,
				markers == 2 ? "Control natural native mob spawning for this world"
				: markers
						? "Archive malformed native mob spawn markers and resume spawning"
						: "Archive corrupt legacy native mob spawn cooldowns and resume spawning");
		lua_setfield(L, -2, "description");
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "server");
		lua_setfield(L, -2, "privs");
		lua_pushvalue(L, 1);
		lua_pushinteger(L, markers);
		lua_pushcclosure(L, l_dispatch_native_mob_recovery_command, 2);
		lua_setfield(L, -2, "func");
		if (lua_pcall(L, 2, 0, 0) != 0)
			return lua_error(L);
	}
	return 0;
}

int ModApiFmMob::l_dispatch_native_mob_finalize(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	if (lua_pcall(L, 0, 0, 0) != 0)
		return lua_error(L);
	return l_validate_native_mob_definitions(L);
}

int ModApiFmMob::l_register_native_mob_finalize(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_on_mods_loaded");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_dispatch_native_mob_finalize, 1);
	if (lua_pcall(L, 1, 0, 0) != 0)
		return lua_error(L);
	return 0;
}
