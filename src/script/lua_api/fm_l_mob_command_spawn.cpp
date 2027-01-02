// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <charconv>
#include <sstream>
#include <string>
#include <vector>

#include "server/fm_mob_limits.h"
#include "common/c_converter.h"

int ModApiFmMob::l_chatcommand_native_mob_spawn(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_player_by_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Player is not online");
		return 2;
	}
	const int player = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_command_spawn_args);
	lua_pushvalue(L, 2);
	lua_call(L, 1, 2);
	if (lua_isnil(L, -2)) {
		lua_pushboolean(L, false);
		lua_insert(L, -2);
		return 2;
	}
	const int name = lua_gettop(L) - 1, count = lua_gettop(L);
	lua_getfield(L, 3, "registered_native_mobs");
	lua_pushvalue(L, name);
	lua_gettable(L, -2);
	if (!lua_istable(L, -1)) {
		const std::string message =
				std::string("Unknown native mob '") + lua_tostring(L, name) + "'";
		lua_pushboolean(L, false);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	}
	const int definition = lua_gettop(L);
	lua_getfield(L, definition, "swims");
	const bool swims = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, definition, "initial_properties");
	if (lua_istable(L, -1))
		lua_getfield(L, -1, "collisionbox");
	else
		lua_pushnil(L);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_createtable(L, 6, 0);
		for (int i = 1; i <= 6; ++i) {
			lua_pushnumber(L, i <= 3 ? -0.5 : 0.5);
			lua_rawseti(L, -2, i);
		}
	}
	const int box = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_command_spawn_placement);
	for (const char *method : {"get_pos", "get_look_dir"}) {
		lua_getfield(L, player, method);
		lua_pushvalue(L, player);
		lua_call(L, 1, 1);
	}
	lua_pushvalue(L, box);
	lua_pushvalue(L, count);
	lua_call(L, 4, 4);
	const int placement = lua_gettop(L) - 3;
	lua_pushcfunction(L, l_native_mob_command_spawn);
	for (int i = 0; i < 3; ++i)
		lua_pushvalue(L, placement + i);
	lua_pushvalue(L, count);
	lua_pushvalue(L, placement + 3);
	lua_pushvalue(L, name);
	lua_pushboolean(L, swims);
	lua_pushvalue(L, box);
	lua_call(L, 8, 7);
	const int result = lua_gettop(L) - 6;
	lua_pushcfunction(L, l_native_mob_command_spawn_result);
	lua_pushvalue(L, name);
	lua_pushvalue(L, count);
	lua_pushboolean(L, swims);
	lua_pushvalue(L, result);
	for (int i = 2; i <= 5; ++i)
		lua_pushvalue(L, result + i);
	lua_call(L, 8, 2);
	return 2;
}

int ModApiFmMob::l_native_mob_command_spawn_placement(lua_State *L)
{
	const v3opos_t position = check_v3o(L, 1);
	const v3opos_t direction = check_v3o(L, 2);
	luaL_checktype(L, 3, LUA_TTABLE);
	const lua_Integer count = luaL_checkinteger(L, 4);
	double box[6];
	for (int i = 0; i < 6; ++i) {
		lua_rawgeti(L, 3, i + 1);
		box[i] = luaL_checknumber(L, -1);
		lua_pop(L, 1);
	}
	const double horizontal = std::hypot(direction.X, direction.Z);
	const double dx = horizontal > 0.001 ? direction.X / horizontal : 1.0;
	const double dz = horizontal > 0.001 ? direction.Z / horizontal : 0.0;
	const double spacing = std::max(count > 1 ? 4.0 : 1.0,
			std::ceil(std::max(box[3] - box[0], box[5] - box[2]) + 0.25));
	lua_pushnumber(L, std::floor(position.X + dx * 2 + 0.5));
	lua_pushnumber(L, std::floor(position.Z + dz * 2 + 0.5));
	lua_pushnumber(L, std::floor(position.Y + 0.5));
	lua_pushnumber(L, spacing);
	return 4;
}

int ModApiFmMob::l_native_mob_command_spawn_result(lua_State *L)
{
	const std::string name = luaL_checkstring(L, 1);
	const int count = luaL_checkinteger(L, 2);
	const bool swims = lua_toboolean(L, 3);
	const int spawned = luaL_checkinteger(L, 4);
	const bool in_range = lua_toboolean(L, 5);
	const bool found_ground = lua_toboolean(L, 6);
	const std::string population =
			lua_type(L, 7) == LUA_TSTRING ? lua_tostring(L, 7) : "";
	const std::string insertion = lua_type(L, 8) == LUA_TSTRING ? lua_tostring(L, 8) : "";
	std::string message;
	if (spawned == count) {
		message = "Spawned " + std::to_string(spawned) + " native mob(s) '" + name + "'";
	} else if (spawned > 0) {
		message = "Spawned " + std::to_string(spawned) + " of " + std::to_string(count) +
				  " native mobs '" + name + "'";
		message += !population.empty()
						   ? "; remaining spawns blocked by population limit (" +
									 population + ")"
				   : !insertion.empty()
						   ? "; another position failed: " + insertion
						   : "; remaining positions were obstructed or unavailable";
	} else if (!found_ground) {
		message = !in_range ? "No candidate is within the native mob position range"
				  : swims	? "No loaded water found in front of you for '" + name + "'"
						  : "No loaded, safe ground found in front of you for '" + name +
									"'";
	} else if (!population.empty()) {
		message = "Could not spawn native mob '" + name +
				  "': population limit reached (" + population + ")";
	} else if (!insertion.empty()) {
		message = "Could not spawn native mob '" + name + "': " + insertion;
	} else {
		message = "Could not spawn native mob '" + name +
				  "': " + (swims ? "safe water" : "ground") +
				  " is obstructed or a population limit was reached";
	}
	lua_pushboolean(L, spawned > 0);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int ModApiFmMob::l_chatcommand_native_mob_info(lua_State *L)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_player_by_name");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	if (lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "Player is not online");
		return 2;
	}
	const int player = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_command_info_args);
	lua_pushvalue(L, 2);
	lua_call(L, 1, 3);
	if (!lua_isnil(L, -1)) {
		lua_pushboolean(L, false);
		lua_insert(L, -2);
		return 2;
	}
	lua_pop(L, 1);
	const int species = lua_gettop(L) - 1, radius = lua_gettop(L);
	lua_pushcfunction(L, l_get_native_mob_infos_near);
	lua_getfield(L, player, "get_pos");
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	lua_pushvalue(L, radius);
	lua_pushvalue(L, species);
	lua_call(L, 3, 2);
	const int infos = lua_gettop(L) - 1, matched = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_command_info_rows);
	lua_pushvalue(L, infos);
	lua_call(L, 1, 2);
	const int rows = lua_gettop(L) - 1, shown = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_command_info_status);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 1, 1);
	const int status = lua_gettop(L);
	lua_pushcfunction(L, l_native_mob_command_info_response);
	for (int index : {rows, shown, matched, radius, species, status})
		lua_pushvalue(L, index);
	lua_call(L, 6, 2);
	return 2;
}

int ModApiFmMob::l_register_native_mob_info_command(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_chatcommand");
	lua_remove(L, -2);
	lua_pushliteral(L, "mob_info");
	lua_createtable(L, 0, 4);
	lua_pushliteral(L, "[species] [radius]");
	lua_setfield(L, -2, "params");
	lua_pushliteral(
			L, "Inspect nearby native mobs, optionally filtered by species and radius");
	lua_setfield(L, -2, "description");
	lua_createtable(L, 0, 1);
	lua_pushboolean(L, true);
	lua_setfield(L, -2, "server");
	lua_setfield(L, -2, "privs");
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_chatcommand_native_mob_info, 1);
	lua_setfield(L, -2, "func");
	lua_call(L, 2, 0);
	return 0;
}

int ModApiFmMob::l_native_mob_command_info_response(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const lua_Integer shown = luaL_checkinteger(L, 2);
	const lua_Integer matched = luaL_checkinteger(L, 3);
	const double radius = luaL_checknumber(L, 4);
	const char *species = lua_type(L, 5) == LUA_TSTRING ? lua_tostring(L, 5) : nullptr;
	const char *status = luaL_checkstring(L, 6);
	const std::size_t count = lua_objlen(L, 1);
	std::ostringstream out;
	if (count == 0) {
		out << "No matching native mobs within " << radius << " nodes";
		if (species)
			out << " for " << species;
		out << "; " << status;
	} else {
		for (std::size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, 1, static_cast<int>(i));
			if (i > 1)
				out << '\n';
			const char *row = lua_tostring(L, -1);
			if (row)
				out << row;
			lua_pop(L, 1);
		}
		if (matched > shown)
			out << "\n... " << matched - shown << " more matched mobs omitted";
		out << '\n' << status;
	}
	const std::string result = out.str();
	lua_pushboolean(L, true);
	lua_pushlstring(L, result.data(), result.size());
	return 2;
}

int ModApiFmMob::l_native_mob_command_info_status(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto field = [L](const char *key) {
		lua_getfield(L, 1, key);
		lua_call(L, 0, 1);
		const char *value = lua_tostring(L, -1);
		std::string result = value ? value : "";
		lua_pop(L, 1);
		return result;
	};
	std::ostringstream out;
	out << "spawn cycle " << field("get_successes") << '/' << field("get_attempts")
		<< " groups successful; mobs=" << field("get_mob_count") << "; "
		<< field("summarize_probe_budget")
		<< "; rejects=" << field("summarize_rejections") << ' '
		<< field("summarize_markers") << " recent=";
	lua_getfield(L, 1, "get_rejection_snapshot");
	lua_call(L, 0, 2);
	lua_remove(L, -2);
	if (lua_istable(L, -1)) {
		const int recent = lua_gettop(L);
		for (std::size_t i = 1; i <= lua_objlen(L, recent); ++i) {
			lua_rawgeti(L, recent, static_cast<int>(i));
			if (i > 1)
				out << ", ";
			const char *value = lua_tostring(L, -1);
			if (value)
				out << value;
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_rows(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_createtable(L, 48, 0);
	const int rows = lua_gettop(L);
	int row = 1;
	const std::size_t count = std::min<std::size_t>(lua_objlen(L, 1), 8);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		const int info = lua_gettop(L);
		for (lua_CFunction formatter :
				{l_native_mob_command_info_identity, l_native_mob_command_info_location,
						l_native_mob_command_info_reproduction}) {
			lua_pushcfunction(L, formatter);
			lua_pushvalue(L, info);
			lua_call(L, 1, 1);
			lua_rawseti(L, rows, row++);
		}
		lua_getfield(L, info, "goal_candidates");
		if (lua_istable(L, -1)) {
			lua_pushcfunction(L, l_native_mob_command_info_candidates);
			lua_insert(L, -2);
			lua_call(L, 1, 1);
			lua_rawseti(L, rows, row++);
		} else
			lua_pop(L, 1);
		lua_pushcfunction(L, l_native_mob_command_info_exposure);
		lua_pushvalue(L, info);
		lua_call(L, 1, 1);
		lua_rawseti(L, rows, row++);
		lua_getfield(L, info, "genome");
		if (lua_istable(L, -1)) {
			lua_pushcfunction(L, l_native_mob_command_info_genes);
			lua_insert(L, -2);
			lua_call(L, 1, 1);
			if (!lua_isnil(L, -1))
				lua_rawseti(L, rows, row++);
			else
				lua_pop(L, 1);
		} else
			lua_pop(L, 1);
		lua_pop(L, 1);
	}
	lua_pushinteger(L, count);
	return 2;
}

int ModApiFmMob::l_native_mob_command_info_location(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::ostringstream out;
	lua_getfield(L, 1, "legacy_source_guid");
	if (lua_type(L, -1) == LUA_TSTRING)
		out << "  legacy_source_guid=" << lua_tostring(L, -1) << '\n';
	lua_pop(L, 1);
	lua_getfield(L, 1, "home_is_den");
	const bool den = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "home");
	const v3pos_t home = check_v3pos(L, -1);
	lua_pop(L, 1);
	out << "  home=" << (den ? "den" : "anchor") << " pos=(" << home.X << ',' << home.Y
		<< ',' << home.Z << ')';
	lua_getfield(L, 1, "wander_target");
	if (lua_istable(L, -1)) {
		const v3opos_t target = check_v3o(L, -1);
		out << std::fixed << std::setprecision(2) << "\n  wander_target=(" << target.X
			<< ',' << target.Y << ',' << target.Z << ')';
	}
	lua_pop(L, 1);
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_identity(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto str = [L](const char *name) {
		lua_getfield(L, 1, name);
		const char *value = lua_tostring(L, -1);
		std::string result = value ? value : "";
		lua_pop(L, 1);
		return result;
	};
	const auto num = [L](const char *name) {
		lua_getfield(L, 1, name);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const auto flag = [L](const char *name) {
		lua_getfield(L, 1, name);
		const bool value = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return value;
	};
	std::ostringstream out;
	const std::string guid = str("guid"), birth = str("birth_identity");
	out << str("name") << " guid=" << (guid.empty() ? "unavailable" : guid)
		<< " hp=" << num("hp") << '/' << num("hp_max") << std::fixed
		<< std::setprecision(1) << " hunger=" << num("hunger")
		<< " water=" << num("water_need") << std::setprecision(0)
		<< " level=" << num("level") << std::setprecision(2)
		<< " size=" << num("growth_scale") << std::setprecision(0)
		<< " growth=" << num("growth_age") << '/' << num("growth_duration")
		<< "s adult=" << (flag("adult") ? "yes" : "no")
		<< " tier=" << num("distance_tier");
	if (flag("wild"))
		out << " wild age=" << num("wild_age")
			<< "s despawn=" << num("wild_despawn_timer") << 's';
	else
		out << " resident";
	if (birth != "0") {
		out << " birth=" << birth << " parents=";
		lua_getfield(L, 1, "parent_guids");
		if (lua_istable(L, -1)) {
			const int parents = lua_gettop(L);
			for (std::size_t i = 1; i <= lua_objlen(L, parents); ++i) {
				lua_rawgeti(L, parents, static_cast<int>(i));
				if (i > 1)
					out << ',';
				const char *parent = lua_tostring(L, -1);
				if (parent)
					out << parent;
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	} else
		out << " founder";
	out << " births=" << num("birth_count") << " goal=" << str("goal")
		<< " target=" << str("target") << " failure=" << str("last_failure")
		<< std::setprecision(1) << " heat=" << num("heat") << std::setprecision(2)
		<< " speed=" << num("walk_speed") << '/' << num("run_speed")
		<< " brain=" << str("brain_mode") << " tree=" << str("brain_tree_profile")
		<< " schema=" << str("brain_schema")
		<< " follow=" << (flag("brain_follow_enabled") ? "yes" : "no")
		<< " loaded=" << (flag("brain_model_loaded") ? "yes" : "no")
		<< std::setprecision(0) << " model=" << num("brain_model_id")
		<< " inherited=" << (flag("brain_inherited") ? "yes" : "no");
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_reproduction(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto number = [L](int table, const char *name) {
		lua_getfield(L, table, name);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const auto flag = [L](const char *name) {
		lua_getfield(L, 1, name);
		const bool value = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const double remaining = number(1, "gestation_remaining");
	std::ostringstream out;
	out << std::fixed << std::setprecision(1)
		<< "  reproduction cooldown=" << number(1, "breed_cooldown") << "s gestation=";
	if (flag("gestation_started"))
		out << "active " << remaining << 's';
	else if (remaining > 0)
		out << "waiting " << remaining << 's';
	else
		out << "none";
	out << " birth_pending=" << (flag("birth_pending") ? "yes" : "no");
	lua_getfield(L, 1, "scores");
	if (lua_istable(L, -1)) {
		const int scores = lua_gettop(L);
		out << "\n  goal hints" << std::setprecision(0)
			<< " flee=" << number(scores, "flee") << " food=" << number(scores, "food")
			<< " home=" << number(scores, "return_home")
			<< " wander=" << number(scores, "wander");
	}
	lua_pop(L, 1);
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_exposure(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto number = [L](const char *name) {
		lua_getfield(L, 1, name);
		const double value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return value;
	};
	const auto flag = [L](const char *name) {
		lua_getfield(L, 1, name);
		const bool value = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return value;
	};
	std::ostringstream out;
	out << std::fixed << "  exposure heat=" << std::setprecision(1) << number("heat")
		<< " thermal=" << std::setprecision(3) << number("thermal_exposure")
		<< " contact=" << number("node_contact_exposure")
		<< " lava=" << std::setprecision(1) << number("lava_contact_elapsed")
		<< "s breath=" << number("breath_remaining")
		<< " seeking_air=" << (flag("seeking_air") ? "yes" : "no") << " water_immersion="
		<< (flag("water_immersion_available") ? "" : "unavailable/")
		<< std::setprecision(2) << number("water_immersion")
		<< " seeking_water=" << (flag("seeking_water") ? "yes" : "no");
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_genes(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::ostringstream out;
	out << "  genes ";
	bool first = true;
	for (const char *trait : {"size", "speed", "metabolism", "thermal_tolerance",
				 "caution", "herd_range"}) {
		lua_getfield(L, 1, trait);
		if (lua_istable(L, -1)) {
			const int item = lua_gettop(L);
			lua_getfield(L, item, "alleles");
			lua_rawgeti(L, -1, 1);
			const lua_Integer left = lua_tointeger(L, -1);
			lua_pop(L, 1);
			lua_rawgeti(L, -1, 2);
			const lua_Integer right = lua_tointeger(L, -1);
			lua_pop(L, 2);
			lua_getfield(L, item, "expression");
			const lua_Integer expression = lua_tointeger(L, -1);
			lua_pop(L, 1);
			if (!first)
				out << ' ';
			first = false;
			out << trait << '=' << std::showpos << left << '/' << right << ':'
				<< expression << std::noshowpos;
		}
		lua_pop(L, 1);
	}
	if (first) {
		lua_pushnil(L);
		return 1;
	}
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::ostringstream out;
	out << "  rule candidates ";
	bool first = true;
	for (const char *goal : {"flee", "food", "return_home", "wander"}) {
		lua_getfield(L, 1, goal);
		if (lua_istable(L, -1)) {
			const int candidate = lua_gettop(L);
			lua_getfield(L, candidate, "evaluated");
			const bool evaluated = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, candidate, "eligible");
			const bool eligible = lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, candidate, "score");
			const double score = lua_tonumber(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, candidate, "reason");
			const char *reason = lua_tostring(L, -1);
			if (!first)
				out << ' ';
			first = false;
			out << goal << '='
				<< (!evaluated		  ? "pending"
						   : eligible ? "eligible"
									  : "rejected")
				<< ':' << std::fixed << std::setprecision(0) << score << '('
				<< (reason ? reason : "") << ')';
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	const std::string result = out.str();
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_mob_command_info_args(lua_State *L)
{
	std::istringstream input(luaL_checkstring(L, 1));
	std::string first, second, extra;
	input >> first >> second >> extra;
	const auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 3;
	};
	if (!extra.empty())
		return fail("Usage: /mob_info [species] [radius] (radius 1..128)");
	double radius = 64;
	std::string species;
	if (!first.empty()) {
		char *end = nullptr;
		const double value = std::strtod(first.c_str(), &end);
		if (end != first.c_str() && *end == '\0') {
			if (!second.empty())
				return fail("Usage: /mob_info [species] [radius] (radius 1..128)");
			radius = value;
		} else {
			species = first.find(':') == std::string::npos ? "freeminer:" + first : first;
			if (!second.empty()) {
				radius = std::strtod(second.c_str(), &end);
				if (end == second.c_str() || *end != '\0')
					return fail("Radius must be between 1 and 128 nodes");
			}
		}
	}
	if (!std::isfinite(radius) || radius < 1 || radius > 128)
		return fail("Radius must be between 1 and 128 nodes");
	if (!species.empty()) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "registered_native_mobs");
		lua_getfield(L, -1, species.c_str());
		const bool registered = lua_istable(L, -1);
		lua_pop(L, 3);
		if (!registered) {
			const std::string message = "Unknown native mob species '" + first + "'";
			lua_pushnil(L);
			lua_pushnil(L);
			lua_pushlstring(L, message.data(), message.size());
			return 3;
		}
	}
	if (species.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, species.data(), species.size());
	lua_pushnumber(L, radius);
	lua_pushnil(L);
	return 3;
}

int ModApiFmMob::l_native_mob_command_spawn_args(lua_State *L)
{
	std::istringstream input(luaL_checkstring(L, 1));
	std::vector<std::string> args;
	std::string word;
	while (input >> word) {
		args.push_back(word);
		if (args.size() > 2) {
			lua_pushnil(L);
			lua_pushliteral(L, "Usage: /mob_spawn [species] [count]");
			return 2;
		}
	}
	const auto digits = [](const std::string &text) {
		return !text.empty() && text.find_first_not_of("0123456789") == std::string::npos;
	};
	std::string species = "freeminer:rat";
	std::string count_arg;
	if (!args.empty()) {
		if (args.size() == 1 && digits(args[0]))
			count_arg = args[0];
		else {
			species = args[0];
			if (species.find(':') == std::string::npos)
				species = "freeminer:" + species;
			if (args.size() == 2)
				count_arg = args[1];
		}
	}
	int count = 1;
	if (!count_arg.empty()) {
		const auto result = std::from_chars(
				count_arg.data(), count_arg.data() + count_arg.size(), count);
		if (!digits(count_arg) || result.ec != std::errc{} ||
				result.ptr != count_arg.data() + count_arg.size() || count < 1 ||
				count > 100) {
			lua_pushnil(L);
			lua_pushliteral(L, "Count must be an integer from 1 to 100");
			return 2;
		}
	}
	lua_pushlstring(L, species.data(), species.size());
	lua_pushinteger(L, count);
	return 2;
}

int ModApiFmMob::l_native_mob_command_spawn(lua_State *L)
{
	if (!lua_isnumber(L, 1) || !lua_isnumber(L, 2) || !lua_isnumber(L, 3) ||
			!lua_isnumber(L, 4) || !lua_isnumber(L, 5) || lua_type(L, 6) != LUA_TSTRING ||
			!lua_isboolean(L, 7) || !lua_istable(L, 8)) {
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushboolean(L, false);
		return 7;
	}
	const lua_Number center_x = lua_tonumber(L, 1);
	const lua_Number center_z = lua_tonumber(L, 2);
	const lua_Number y = lua_tonumber(L, 3);
	const lua_Number count_number = lua_tonumber(L, 4);
	const lua_Number spacing_number = lua_tonumber(L, 5);
	if (!std::isfinite(center_x) || !std::isfinite(center_z) || !std::isfinite(y) ||
			!std::isfinite(count_number) || !std::isfinite(spacing_number) ||
			std::floor(center_x) != center_x || std::floor(center_z) != center_z ||
			std::floor(y) != y || std::floor(count_number) != count_number ||
			std::floor(spacing_number) != spacing_number || count_number < 1 ||
			count_number > 100 || spacing_number < 1 || spacing_number > 4096 ||
			std::abs(center_x) > fm_mob_limits::max_position_nodes ||
			std::abs(center_z) > fm_mob_limits::max_position_nodes ||
			std::abs(y) > fm_mob_limits::max_position_nodes) {
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushboolean(L, false);
		return 7;
	}
	const int base_top = lua_gettop(L);
	const lua_Integer count = lua_tointeger(L, 4);
	const lua_Integer spacing = lua_tointeger(L, 5);
	const lua_Integer max_attempts = std::min<lua_Integer>(count * 8, 800);
	const lua_Integer max_radius =
			static_cast<lua_Integer>(std::ceil(std::sqrt(max_attempts)));
	int spawned = 0;
	int attempts = 0;
	bool in_range = false;
	bool found_ground = false;
	bool permanent_population_block = false;
	std::string population_failure;
	std::string insertion_failure;
	const auto try_column = [&](lua_Integer x, lua_Integer z) {
		if (permanent_population_block)
			return;
		++attempts;
		const pos_t limit = fm_mob_limits::max_position_nodes;
		if (x < -limit || x > limit || z < -limit || z > limit)
			return;
		lua_pushcfunction(L, l_native_mob_command_spawn_column);
		lua_pushinteger(L, x);
		lua_pushvalue(L, 3);
		lua_pushinteger(L, z);
		lua_pushvalue(L, 7);
		lua_pushvalue(L, 8);
		if (lua_pcall(L, 5, 3, 0) != 0) {
			lua_pop(L, 1);
			return;
		}
		const int column_result = lua_gettop(L) - 2;
		if (!lua_istable(L, column_result) || !lua_isboolean(L, column_result + 1) ||
				!lua_isboolean(L, column_result + 2)) {
			lua_settop(L, base_top);
			return;
		}
		in_range = in_range || lua_toboolean(L, column_result + 1);
		found_ground = found_ground || lua_toboolean(L, column_result + 2);
		const std::size_t candidates = lua_objlen(L, column_result);
		for (std::size_t i = 1; i <= candidates; ++i) {
			lua_pushcfunction(L, l_add_native_mob);
			lua_rawgeti(L, column_result, static_cast<int>(i));
			lua_pushvalue(L, 6);
			if (lua_pcall(L, 2, 7, 0) != 0) {
				lua_pop(L, 1);
				insertion_failure = "insertion_exception";
				continue;
			}
			const int insertion = lua_gettop(L) - 6;
			if (!lua_isnil(L, insertion)) {
				++spawned;
				lua_settop(L, base_top);
				return;
			}
			const char *failure = lua_type(L, insertion + 1) == LUA_TSTRING
										  ? lua_tostring(L, insertion + 1)
										  : "commit_rejected";
			if (lua_toboolean(L, insertion + 2)) {
				population_failure = lua_type(L, insertion + 4) == LUA_TSTRING
											 ? lua_tostring(L, insertion + 4)
											 : failure;
				permanent_population_block = lua_toboolean(L, insertion + 3);
			} else {
				insertion_failure = failure;
			}
			lua_settop(L, column_result + 2);
			if (permanent_population_block)
				break;
		}
		lua_settop(L, base_top);
	};
	for (lua_Integer radius = 0; radius <= max_radius && spawned < count &&
								 attempts < max_attempts && !permanent_population_block;
			++radius) {
		for (lua_Integer dx = -radius;
				dx <= radius && spawned < count && attempts < max_attempts &&
				!permanent_population_block;
				++dx) {
			for (lua_Integer dz = -radius;
					dz <= radius && spawned < count && attempts < max_attempts &&
					!permanent_population_block;
					++dz) {
				if (std::max(std::abs(dx), std::abs(dz)) != radius)
					continue;
				try_column(static_cast<lua_Integer>(center_x) + dx * spacing,
						static_cast<lua_Integer>(center_z) + dz * spacing);
			}
		}
	}
	lua_pushinteger(L, spawned);
	lua_pushinteger(L, attempts);
	lua_pushboolean(L, in_range);
	lua_pushboolean(L, found_ground);
	if (population_failure.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, population_failure.data(), population_failure.size());
	if (insertion_failure.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, insertion_failure.data(), insertion_failure.size());
	lua_pushboolean(L, permanent_population_block);
	return 7;
}
