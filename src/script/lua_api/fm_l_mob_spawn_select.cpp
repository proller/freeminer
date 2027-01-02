// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "serverenvironment.h"
#include "util/numeric.h"

namespace
{
constexpr const char *FM_MOB_SPAWN_RULE_CONTEXT_METATABLE =
		"freeminer.mob_spawn_rule_context";

struct FmMobSpawnRuleContext
{
	struct Rule
	{
		std::string name;
		bool enabled = true;
		int lua_rule_ref = LUA_NOREF;
		lua_Number weight = 0.0;
		lua_Number time_min = 0.0;
		lua_Number time_max = 0.0;
		lua_Integer group_min = 1;
		lua_Integer group_max = 1;
		lua_Number cooldown = 0.0;
		lua_Integer landmark_cell_size = 0;
		lua_Number max_player_distance = 48.0;
	};

	std::vector<Rule> rules;
};

FmMobSpawnRuleContext *testContext(lua_State *L, int index)
{
	if (!lua_isuserdata(L, index) || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, FM_MOB_SPAWN_RULE_CONTEXT_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches ? static_cast<FmMobSpawnRuleContext *>(lua_touserdata(L, index))
				   : nullptr;
}

int gcContext(lua_State *L)
{
	auto *context = testContext(L, 1);
	if (context) {
		for (auto &rule : context->rules) {
			if (rule.lua_rule_ref != LUA_NOREF) {
				luaL_unref(L, LUA_REGISTRYINDEX, rule.lua_rule_ref);
				rule.lua_rule_ref = LUA_NOREF;
			}
		}
		context->~FmMobSpawnRuleContext();
	}
	return 0;
}

bool ruleActiveAtTime(const FmMobSpawnRuleContext::Rule &rule, lua_Number time)
{
	if (rule.time_min < 0.0 && rule.time_max < 0.0)
		return true;
	if (rule.time_min < 0.0 || rule.time_max < 0.0)
		return false;
	if (rule.time_min <= rule.time_max)
		return time >= rule.time_min && time < rule.time_max;
	return time >= rule.time_min || time < rule.time_max;
}

void pushRule(lua_State *L, int rules_index, const FmMobSpawnRuleContext::Rule &rule)
{
	lua_pushlstring(L, rule.name.data(), rule.name.size());
	if (rule.lua_rule_ref != LUA_NOREF) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, rule.lua_rule_ref);
		return;
	}
	if (rules_index == 0 || !lua_istable(L, rules_index)) {
		lua_pushnil(L);
		return;
	}
	lua_pushvalue(L, -1);
	lua_gettable(L, rules_index);
}

FmMobSpawnRuleContext compileContext(
		lua_State *L, int names_index, int rules_index, bool retain_rule_refs = true)
{
	FmMobSpawnRuleContext context;
	const std::size_t count = lua_objlen(L, names_index);
	context.rules.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, names_index, static_cast<lua_Integer>(i));
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			continue;
		}
		const std::string name(lua_tostring(L, -1));
		lua_pop(L, 1);
		lua_getfield(L, rules_index, name.c_str());
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		FmMobSpawnRuleContext::Rule rule;
		rule.name = name;
		lua_getfield(L, -1, "enabled");
		rule.enabled = !lua_isboolean(L, -1) || lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "weight");
		rule.weight = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "time_min");
		rule.time_min = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "time_max");
		rule.time_max = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "group_min");
		if (lua_isnumber(L, -1))
			rule.group_min = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "group_max");
		if (lua_isnumber(L, -1))
			rule.group_max = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "cooldown");
		if (lua_isnumber(L, -1))
			rule.cooldown = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "landmark_cell_size");
		if (lua_isnumber(L, -1))
			rule.landmark_cell_size = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, -1, "max_player_distance");
		if (lua_isnumber(L, -1))
			rule.max_player_distance = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_pop(L, 1);
		if (!std::isfinite(rule.weight) || rule.weight <= 0.0 ||
				!std::isfinite(rule.time_min) || !std::isfinite(rule.time_max) ||
				!std::isfinite(rule.cooldown) || rule.cooldown < 0.0 ||
				rule.group_min < 1 || rule.group_max > 16 ||
				rule.group_min > rule.group_max || rule.landmark_cell_size < 0 ||
				rule.landmark_cell_size > 4096)
			continue;
		if (retain_rule_refs) {
			lua_getfield(L, rules_index, name.c_str());
			lua_pushvalue(L, -1);
			rule.lua_rule_ref = luaL_ref(L, LUA_REGISTRYINDEX);
			lua_pop(L, 1);
		}
		context.rules.push_back(std::move(rule));
	}
	return context;
}

int chooseSpawnRule(lua_State *L, const FmMobSpawnRuleContext &context, int rules_index,
		lua_Number time, bool include_rule_table = true, bool include_scalars = false)
{
	const int result_count = include_rule_table ? (include_scalars ? 6 : 2) : 5;
	if (!std::isfinite(time)) {
		for (int i = 0; i < result_count; ++i)
			lua_pushnil(L);
		return result_count;
	}
	lua_Number total = 0.0;
	for (const auto &rule : context.rules)
		if (rule.enabled && ruleActiveAtTime(rule, time))
			total += rule.weight;
	if (!std::isfinite(total) || total <= 0.0) {
		for (int i = 0; i < result_count; ++i)
			lua_pushnil(L);
		return result_count;
	}

	// Use the shared Lua RNG and consume one draw for a nonempty rule pool.
	lua_getglobal(L, "math");
	lua_getfield(L, -1, "random");
	lua_remove(L, -2);
	if (lua_pcall(L, 0, 1, 0) != 0)
		return lua_error(L);
	lua_Number selected = lua_tonumber(L, -1) * total;
	lua_pop(L, 1);
	for (const auto &rule : context.rules) {
		if (!rule.enabled || !ruleActiveAtTime(rule, time))
			continue;
		selected -= rule.weight;
		if (selected <= 0.0) {
			if (include_rule_table) {
				pushRule(L, rules_index, rule);
			} else {
				lua_pushlstring(L, rule.name.data(), rule.name.size());
			}
			if (include_scalars || !include_rule_table) {
				lua_pushnumber(L, rule.cooldown);
				lua_pushinteger(L, rule.landmark_cell_size);
				lua_pushinteger(L, rule.group_min);
				lua_pushinteger(L, rule.group_max);
			}
			return result_count;
		}
	}
	for (int i = 0; i < result_count; ++i)
		lua_pushnil(L);
	return result_count;
}
} // namespace

int fmMobChooseSpawnRule(lua_State *L, int context_index, int rules_index)
{
	auto *context = testContext(L, context_index);
	if (!context || (rules_index != 0 && !lua_isnil(L, rules_index) &&
							!lua_istable(L, rules_index))) {
		for (int i = 0; i < 5; ++i)
			lua_pushnil(L);
		return 5;
	}
	if (rules_index != 0 && lua_isnil(L, rules_index))
		rules_index = 0;
	auto *env = dynamic_cast<ServerEnvironment *>(ModApiBase::getEnv(L));
	const lua_Number time =
			env ? env->getTimeOfDayF() : std::numeric_limits<lua_Number>::quiet_NaN();
	return chooseSpawnRule(L, *context, rules_index, time, false, true);
}

int fmMobChooseSpawnGroupSize(lua_State *L, int context_index, int name_index)
{
	auto *context = testContext(L, context_index);
	std::size_t name_length = 0;
	const char *name = lua_tolstring(L, name_index, &name_length);
	if (!context || !name || name_length == 0) {
		lua_pushnil(L);
		return 1;
	}
	const auto rule = std::find_if(context->rules.begin(), context->rules.end(),
			[name, name_length](const auto &candidate) {
				return candidate.name.size() == name_length &&
					   candidate.name.compare(0, name_length, name, name_length) == 0;
			});
	if (rule == context->rules.end()) {
		lua_pushnil(L);
		return 1;
	}
	lua_getglobal(L, "math");
	lua_getfield(L, -1, "random");
	lua_remove(L, -2);
	lua_pushinteger(L, rule->group_min);
	lua_pushinteger(L, rule->group_max);
	if (lua_pcall(L, 2, 1, 0) != 0)
		return lua_error(L);
	return 1;
}

std::optional<lua_Integer> fmMobSelectSpawnGroupSize(
		lua_State *L, int context_index, int name_index)
{
	auto *context = testContext(L, context_index);
	std::size_t name_length = 0;
	const char *name = lua_tolstring(L, name_index, &name_length);
	if (!context || !name || name_length == 0)
		return std::nullopt;
	const auto rule = std::find_if(context->rules.begin(), context->rules.end(),
			[name, name_length](const auto &candidate) {
				return candidate.name.size() == name_length &&
					   candidate.name.compare(0, name_length, name, name_length) == 0;
			});
	if (rule == context->rules.end() || rule->group_min < 1 ||
			rule->group_max < rule->group_min || rule->group_max > 16)
		return std::nullopt;
	return myrand_range(
			static_cast<int>(rule->group_min), static_cast<int>(rule->group_max));
}

bool fmMobPushSpawnRule(lua_State *L, int context_index, int name_index)
{
	auto *context = testContext(L, context_index);
	std::size_t name_length = 0;
	const char *name = lua_tolstring(L, name_index, &name_length);
	if (!context || !name || name_length == 0)
		return false;
	const auto rule = std::find_if(context->rules.begin(), context->rules.end(),
			[name, name_length](const auto &candidate) {
				return candidate.name.size() == name_length &&
					   candidate.name.compare(0, name_length, name, name_length) == 0;
			});
	if (rule == context->rules.end() || rule->lua_rule_ref == LUA_NOREF)
		return false;
	lua_rawgeti(L, LUA_REGISTRYINDEX, rule->lua_rule_ref);
	return lua_istable(L, -1);
}

lua_Number fmMobMaximumSpawnDistance(lua_State *L, int context_index)
{
	auto *context = testContext(L, context_index);
	if (!context)
		return std::numeric_limits<lua_Number>::quiet_NaN();
	lua_Number maximum = 0.0;
	for (const auto &rule : context->rules)
		maximum = std::max(maximum, rule.max_player_distance);
	return maximum;
}

bool fmMobIsLandmarkSpawnRule(lua_State *L, int context_index, int name_index)
{
	auto *context = testContext(L, context_index);
	if (!context || lua_type(L, name_index) != LUA_TSTRING)
		return false;
	std::size_t name_length = 0;
	const char *name = lua_tolstring(L, name_index, &name_length);
	const auto rule = std::find_if(context->rules.begin(), context->rules.end(),
			[name, name_length](const auto &candidate) {
				return candidate.name.size() == name_length &&
					   candidate.name.compare(0, name_length, name, name_length) == 0;
			});
	if (rule == context->rules.end() || rule->landmark_cell_size <= 0)
		return false;
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, "registered_native_mobs");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, name, name_length);
	lua_gettable(L, -2);
	const bool registered = lua_istable(L, -1);
	lua_pop(L, 2);
	return registered;
}

bool fmMobSpawnRuleContextHasRules(lua_State *L, int context_index)
{
	auto *context = testContext(L, context_index);
	return context && !context->rules.empty();
}

int ModApiFmMob::l_native_mob_spawn_rule_context(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	FmMobSpawnRuleContext context = compileContext(L, 1, 2);
	if (context.rules.empty()) {
		lua_pushnil(L);
		return 1;
	}
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnRuleContext));
	new (storage) FmMobSpawnRuleContext(std::move(context));
	if (luaL_newmetatable(L, FM_MOB_SPAWN_RULE_CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	lua_getglobal(L, "core");
	lua_pushvalue(L, -2);
	lua_pushvalue(L, 2);
	lua_pushcclosure(
			L,
			[](lua_State *state) -> int {
				if (lua_type(state, 1) != LUA_TSTRING || !lua_isboolean(state, 2)) {
					lua_pushboolean(state, false);
					lua_pushliteral(
							state, "expected a species name and boolean enabled state");
					return 2;
				}
				lua_pushvalue(state, 1);
				lua_gettable(state, lua_upvalueindex(2));
				if (!lua_istable(state, -1)) {
					lua_pushboolean(state, false);
					lua_pushliteral(state, "no natural spawn rule for species");
					return 2;
				}
				const int rule = lua_gettop(state);
				lua_pushcfunction(state, l_native_mob_spawn_rule_set_enabled);
				lua_pushvalue(state, lua_upvalueindex(1));
				lua_pushvalue(state, 1);
				lua_pushvalue(state, 2);
				if (lua_pcall(state, 3, 1, 0) != 0)
					return lua_error(state);
				if (!lua_toboolean(state, -1)) {
					lua_pushliteral(
							state, "native spawn rule context does not contain species");
					return 2;
				}
				lua_pushvalue(state, 2);
				lua_setfield(state, rule, "enabled");
				return 1;
			},
			2);
	lua_setfield(L, -2, "set_native_mob_spawn_rule_enabled");
	lua_pop(L, 1);
	return 1;
}

int ModApiFmMob::l_native_mob_species_in_groups(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	std::unordered_set<std::string> wanted;
	for (int i = 1, count = lua_objlen(L, 1); i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		if (lua_type(L, -1) == LUA_TSTRING)
			wanted.emplace(lua_tostring(L, -1));
		lua_pop(L, 1);
	}
	if (wanted.empty()) {
		lua_newtable(L);
		return 1;
	}

	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		return 1;
	}
	lua_getfield(L, -1, "registered_native_mobs");
	lua_remove(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		return 1;
	}
	const int registered = lua_gettop(L);
	std::vector<std::string> species;
	lua_pushnil(L);
	while (lua_next(L, registered) != 0) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const std::string name(lua_tostring(L, -2));
			lua_getfield(L, -1, "groups");
			if (lua_istable(L, -1)) {
				for (int i = 1, count = lua_objlen(L, -1); i <= count; ++i) {
					lua_rawgeti(L, -1, i);
					const bool match = lua_type(L, -1) == LUA_TSTRING &&
									   wanted.find(lua_tostring(L, -1)) != wanted.end();
					lua_pop(L, 1);
					if (match) {
						species.push_back(name);
						break;
					}
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	std::sort(species.begin(), species.end());
	lua_createtable(L, static_cast<int>(species.size()), 0);
	for (std::size_t i = 0; i < species.size(); ++i) {
		lua_pushlstring(L, species[i].data(), species[i].size());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_rule_set_enabled(lua_State *L)
{
	auto *context = testContext(L, 1);
	std::size_t name_length = 0;
	const char *name = lua_tolstring(L, 2, &name_length);
	if (!context || !name || name_length == 0 || !lua_isboolean(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const bool enabled = lua_toboolean(L, 3);
	const auto rule = std::find_if(context->rules.begin(), context->rules.end(),
			[name, name_length](const auto &candidate) {
				return candidate.name.size() == name_length &&
					   candidate.name.compare(0, name_length, name, name_length) == 0;
			});
	if (rule == context->rules.end()) {
		lua_pushboolean(L, false);
		return 1;
	}
	rule->enabled = enabled;
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_rule_is_landmark(lua_State *L)
{
	lua_pushboolean(L, fmMobIsLandmarkSpawnRule(L, 1, 2));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_rule_context_has_rules(lua_State *L)
{
	lua_pushboolean(L, fmMobSpawnRuleContextHasRules(L, 1));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_group_size(lua_State *L)
{
	std::size_t name_length = 0;
	luaL_checklstring(L, 2, &name_length);
	return fmMobChooseSpawnGroupSize(L, 1, 2);
}

int ModApiFmMob::l_native_mob_choose_spawn_rule(lua_State *L)
{
	const auto currentTime = [L]() -> lua_Number {
		if (!lua_isnoneornil(L, 3))
			return luaL_checknumber(L, 3);
		auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
		return env ? env->getTimeOfDayF() : std::numeric_limits<lua_Number>::quiet_NaN();
	};
	auto *context = testContext(L, 1);
	if (context && lua_istable(L, 2)) {
		return chooseSpawnRule(L, *context, 2, currentTime());
	}
	if (lua_istable(L, 1) && lua_istable(L, 2)) {
		const FmMobSpawnRuleContext legacy_context = compileContext(L, 1, 2, false);
		return chooseSpawnRule(L, legacy_context, 2, currentTime());
	}
	lua_pushnil(L);
	lua_pushnil(L);
	return 2;
}
