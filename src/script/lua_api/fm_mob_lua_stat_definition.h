// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "server/fm_mob_definition.h"

namespace fm_mob_lua
{
inline std::vector<FmMobStatDefinition> readMobStatDefaults(
		lua_State *L, double seek_fraction, const std::string &context)
{
	const int table = lua_gettop(L);
	std::vector<FmMobStatDefinition> result;
	if (lua_isnil(L, table))
		return result;
	if (!lua_istable(L, table))
		throw LuaError(context + " field 'stats' must be a table");
	for (lua_pushnil(L); lua_next(L, table);) {
		if (result.size() >= 16 || lua_type(L, -2) != LUA_TSTRING)
			throw LuaError(context + " has too many stat slots or an invalid slot ID");
		const std::string id = lua_tostring(L, -2);
		if (!fm_mob_valid_stat_id(id) || !lua_istable(L, -1))
			throw LuaError(context + " has an invalid stat slot '" + id + "'");
		const int slot = lua_gettop(L);
		auto number = [&](const char *field, double fallback, double minimum,
							  double maximum) {
			lua_getfield(L, slot, field);
			const bool missing = lua_isnil(L, -1);
			if (!missing && lua_type(L, -1) != LUA_TNUMBER)
				throw LuaError(
						context + " stat '" + id + "' has an invalid '" + field + "'");
			const lua_Number value = missing ? fallback : lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(value) || value < minimum || value > maximum)
				throw LuaError(
						context + " stat '" + id + "' has an invalid '" + field + "'");
			return static_cast<float>(value);
		};
		FmMobStatDefinition definition;
		definition.id = id;
		definition.minimum = number("min", 0.0, -1000.0, 1000.0);
		definition.maximum = number("max", 100.0, -1000.0, 1000.0);
		if (definition.minimum > definition.maximum)
			throw LuaError(context + " stat '" + id + "' has inverted bounds");
		definition.initial = number(
				"initial", definition.minimum, definition.minimum, definition.maximum);
		definition.rate = number("rate", 0.0, -1000.0, 1000.0);
		definition.seek_below = number("seek_below",
				definition.minimum +
						(definition.maximum - definition.minimum) * seek_fraction,
				definition.minimum, definition.maximum);
		lua_getfield(L, slot, "seek_food");
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
			throw LuaError(context + " stat '" + id + "' has a non-boolean seek_food");
		definition.seek_food = lua_toboolean(L, -1);
		lua_pop(L, 1);
		result.emplace_back(std::move(definition));
		lua_pop(L, 1);
	}
	std::sort(result.begin(), result.end(),
			[](const auto &a, const auto &b) { return a.id < b.id; });
	return result;
}

inline std::vector<std::pair<std::string, float>> readMobFoodStatEffects(
		lua_State *L, const std::string &context)
{
	const int table = lua_gettop(L);
	std::vector<std::pair<std::string, float>> effects;
	if (lua_isnil(L, table))
		return effects;
	if (!lua_istable(L, table))
		throw LuaError(context + " field 'food_stats' must be a table");
	for (lua_pushnil(L); lua_next(L, table);) {
		if (effects.size() >= 16 || lua_type(L, -2) != LUA_TSTRING)
			throw LuaError(
					context + " has too many food stat effects or an invalid stat ID");
		const std::string id = lua_tostring(L, -2);
		const lua_Number value = lua_tonumber(L, -1);
		if (!fm_mob_valid_stat_id(id) || lua_type(L, -1) != LUA_TNUMBER ||
				!std::isfinite(value) || value < -1000.0 || value > 1000.0)
			throw LuaError(context + " has an invalid food stat effect for '" + id + "'");
		effects.emplace_back(id, static_cast<float>(value));
		lua_pop(L, 1);
	}
	std::sort(effects.begin(), effects.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	return effects;
}

inline void validateMobStatConfiguration(const std::vector<FmMobStatDefinition> &stats,
		const std::vector<std::pair<std::string, float>> &effects,
		const std::string &context)
{
	for (const auto &[id, amount] : effects) {
		const auto it = std::find_if(stats.begin(), stats.end(),
				[&](const auto &stat) { return stat.id == id; });
		if (it != stats.end() && (!it->seek_food || amount > 0.0f))
			continue;
		throw LuaError(
				context + " has food stats without a matching positive food effect");
	}
	for (const auto &stat : stats) {
		if (!stat.seek_food)
			continue;
		const auto it = std::find_if(effects.begin(), effects.end(),
				[&](const auto &effect) { return effect.first == stat.id; });
		if (it == effects.end())
			throw LuaError(context + " stat '" + stat.id +
						   "' has seek_food without a matching food_stats effect");
	}
}

inline void readMobStatTables(lua_State *L, int definition, FmMobDefinition *out,
		const std::string &context, double seek_fraction = 0.85)
{
	lua_getfield(L, definition, "stats");
	out->stat_defaults = readMobStatDefaults(L, seek_fraction, context);
	lua_pop(L, 1);
	lua_getfield(L, definition, "food_stats");
	out->food_stat_effects = readMobFoodStatEffects(L, context);
	lua_pop(L, 1);
	validateMobStatConfiguration(out->stat_defaults, out->food_stat_effects, context);
}
} // namespace fm_mob_lua
