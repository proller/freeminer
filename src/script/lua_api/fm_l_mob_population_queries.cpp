// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/c_content.h"
#include "common/c_converter.h"
#include "daynightratio.h"
#include "emerge.h"
#include "gamedef.h"
#include "lua_api/l_object.h"
#include "mapblock.h"
#include "mapgen/mg_biome.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_path.h"
#include "server/fm_mob_population.h"
#include "server/fm_mob_trace.h"
#include "server.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "server/serveractiveobject.h"
#include "util/numeric.h"

namespace
{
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
}

int ModApiFmMob::l_get_native_mob_summary(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t field_count = lua_objlen(L, 2);
	if (field_count == 0 || field_count > 16)
		throw LuaError("get_native_mob_summary: expected 1 to 16 field names");
	enum SummaryField : std::uint32_t
	{
		Name = 1u << 0,
		Guid = 1u << 1,
		Goal = 1u << 2,
		Hp = 1u << 3,
		HpMax = 1u << 4,
		Hunger = 1u << 5,
		Home = 1u << 6,
		HomeIsDen = 1u << 7,
		Wild = 1u << 8,
		WildAge = 1u << 9,
		WildDespawnTimer = 1u << 10,
		DistanceTier = 1u << 11,
		Position = 1u << 12,
		Adult = 1u << 13,
		GrowthScale = 1u << 14,
		GrowthAge = 1u << 15,
		GrowthDuration = 1u << 16,
		Heat = 1u << 17,
		LastFailure = 1u << 18,
		Target = 1u << 19,
		WaterNeed = 1u << 20,
	};
	static const std::unordered_map<std::string_view, std::uint32_t> valid_fields = {
			{"name", Name}, {"guid", Guid}, {"goal", Goal}, {"hp", Hp}, {"hp_max", HpMax},
			{"hunger", Hunger}, {"home", Home}, {"home_is_den", HomeIsDen},
			{"wild", Wild}, {"wild_age", WildAge},
			{"wild_despawn_timer", WildDespawnTimer}, {"distance_tier", DistanceTier},
			{"position", Position}, {"adult", Adult}, {"growth_scale", GrowthScale},
			{"growth_age", GrowthAge}, {"growth_duration", GrowthDuration},
			{"heat", Heat}, {"last_failure", LastFailure}, {"target", Target},
			{"water_need", WaterNeed}};
	std::uint32_t fields = 0;
	for (std::size_t i = 1; i <= field_count; ++i) {
		lua_rawgeti(L, 2, i);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			throw LuaError("get_native_mob_summary: field names must be strings");
		}
		const char *field = lua_tostring(L, -1);
		const auto found = valid_fields.find(field);
		if (found == valid_fields.end() || (fields & found->second) != 0) {
			const std::string field_name(field);
			lua_pop(L, 1);
			throw LuaError("get_native_mob_summary: unknown or duplicate field '" +
						   field_name + "'");
		}
		lua_pop(L, 1);
		fields |= found->second;
	}
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	auto wants = [fields](SummaryField field) { return (fields & field) != 0; };
	lua_createtable(L, 0, static_cast<int>(field_count));
	const int result = lua_gettop(L);
	if (wants(Name)) {
		const std::string value = mob->getName();
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, result, "name");
	}
	if (wants(Guid)) {
		const std::string value = mob->getGUID();
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, result, "guid");
	}
	if (wants(Goal)) {
		const std::string value = mob->getCurrentGoal();
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, result, "goal");
	}
	if (wants(Hp)) {
		lua_pushinteger(L, mob->getHP());
		lua_setfield(L, result, "hp");
	}
	if (wants(HpMax)) {
		lua_pushinteger(L, mob->getMaxHP());
		lua_setfield(L, result, "hp_max");
	}
	if (wants(Hunger)) {
		lua_pushnumber(L, mob->getHunger());
		lua_setfield(L, result, "hunger");
	}
	if (wants(Home)) {
		push_v3pos(L, mob->getHomePosition());
		lua_setfield(L, result, "home");
	}
	if (wants(HomeIsDen)) {
		lua_pushboolean(L, mob->isHomeDen());
		lua_setfield(L, result, "home_is_den");
	}
	if (wants(Wild)) {
		lua_pushboolean(L, mob->isWild());
		lua_setfield(L, result, "wild");
	}
	if (wants(WildAge)) {
		lua_pushinteger(L, mob->getWildAge());
		lua_setfield(L, result, "wild_age");
	}
	if (wants(WildDespawnTimer)) {
		lua_pushinteger(L, mob->getWildDespawnTimer());
		lua_setfield(L, result, "wild_despawn_timer");
	}
	if (wants(DistanceTier)) {
		lua_pushinteger(L, mob->getDistanceTier());
		lua_setfield(L, result, "distance_tier");
	}
	if (wants(Position)) {
		pushFloatPos(L, mob->getBasePosition());
		lua_setfield(L, result, "position");
	}
	if (wants(Adult)) {
		lua_pushboolean(L, mob->isAdultForMating());
		lua_setfield(L, result, "adult");
	}
	if (wants(GrowthScale)) {
		lua_pushnumber(L, mob->getGrowthScale());
		lua_setfield(L, result, "growth_scale");
	}
	if (wants(GrowthAge)) {
		lua_pushnumber(L, mob->getGrowthAge());
		lua_setfield(L, result, "growth_age");
	}
	if (wants(GrowthDuration)) {
		lua_pushnumber(L, mob->getGrowthDuration());
		lua_setfield(L, result, "growth_duration");
	}
	if (wants(Heat)) {
		lua_pushnumber(L, mob->getLastHeat());
		lua_setfield(L, result, "heat");
	}
	if (wants(LastFailure)) {
		const std::string value = mob->getLastDecisionFailure();
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, result, "last_failure");
	}
	if (wants(Target)) {
		const std::string value = mob->getSelectedTarget();
		lua_pushlstring(L, value.data(), value.size());
		lua_setfield(L, result, "target");
	}
	if (wants(WaterNeed)) {
		lua_pushnumber(L, mob->getWaterNeed());
		lua_setfield(L, result, "water_need");
	}
	return 1;
}

int ModApiFmMob::l_get_native_mob_scalar(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	const char *field = luaL_checkstring(L, 2);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	if (std::string_view(field) == "hunger") {
		lua_pushnumber(L, mob->getHunger());
		return 1;
	}
	if (std::string_view(field) == "last_failure") {
		const std::string &value = mob->getLastDecisionFailure();
		lua_pushlstring(L, value.data(), value.size());
		return 1;
	}
	throw LuaError("get_native_mob_scalar: unknown field '" + std::string(field) + "'");
}

int ModApiFmMob::l_get_native_mob_info(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	const int result = lua_gettop(L);
	lua_pushlstring(L, mob->getName().data(), mob->getName().size());
	lua_setfield(L, result, "name");
	const std::string guid = mob->getGUID();
	lua_pushlstring(L, guid.data(), guid.size());
	lua_setfield(L, result, "guid");
	const std::string &legacy_source_guid = mob->getLegacySourceGUID();
	if (!legacy_source_guid.empty()) {
		lua_pushlstring(L, legacy_source_guid.data(), legacy_source_guid.size());
		lua_setfield(L, result, "legacy_source_guid");
	}
	lua_pushlstring(L, mob->getCurrentGoal().data(), mob->getCurrentGoal().size());
	lua_setfield(L, result, "goal");
	lua_pushinteger(L, mob->getHP());
	lua_setfield(L, result, "hp");
	lua_pushinteger(L, mob->getMaxHP());
	lua_setfield(L, result, "hp_max");
	lua_pushnumber(L, mob->getHunger());
	lua_setfield(L, result, "hunger");
	lua_pushnumber(L, mob->getWaterNeed());
	lua_setfield(L, result, "water_need");
	lua_pushnumber(L, mob->getWalkSpeed());
	lua_setfield(L, result, "walk_speed");
	lua_pushnumber(L, mob->getRunSpeed());
	lua_setfield(L, result, "run_speed");
	lua_pushlstring(L, mob->getBrainMode().data(), mob->getBrainMode().size());
	lua_setfield(L, result, "brain_mode");
	const std::string brain_tree_profile = mob->getBrainTreeProfile();
	lua_pushlstring(L, brain_tree_profile.data(), brain_tree_profile.size());
	lua_setfield(L, result, "brain_tree_profile");
	lua_pushlstring(L, mob->getBrainSchema().data(), mob->getBrainSchema().size());
	lua_setfield(L, result, "brain_schema");
	lua_pushboolean(L, mob->hasBrainFollowLeaf());
	lua_setfield(L, result, "brain_follow_enabled");
	lua_pushboolean(L, mob->hasBrainModel());
	lua_setfield(L, result, "brain_model_loaded");
	lua_pushinteger(L, mob->getBrainModelId());
	lua_setfield(L, result, "brain_model_id");
	lua_pushboolean(L, mob->hasInheritedBrain());
	lua_setfield(L, result, "brain_inherited");
	lua_createtable(L, 0, mob->getDefinition().stat_defaults.size());
	for (const auto &[id, value] : mob->getStats()) {
		lua_pushnumber(L, value);
		lua_setfield(L, -2, id.c_str());
	}
	lua_setfield(L, result, "stats");
	lua_pushinteger(L, mob->getLevel());
	lua_setfield(L, result, "level");
	const std::string birth_identity = std::to_string(mob->getBirthIdentity());
	lua_pushlstring(L, birth_identity.data(), birth_identity.size());
	lua_setfield(L, result, "birth_identity");
	lua_pushinteger(L, mob->getBirthCount());
	lua_setfield(L, result, "birth_count");
	lua_pushnumber(L, mob->getBreedCooldown());
	lua_setfield(L, result, "breed_cooldown");
	lua_pushnumber(L, mob->getGestationRemaining());
	lua_setfield(L, result, "gestation_remaining");
	lua_pushboolean(L, mob->isGestationStarted());
	lua_setfield(L, result, "gestation_started");
	lua_pushboolean(L, mob->isBirthPending());
	lua_setfield(L, result, "birth_pending");
	lua_createtable(L, 2, 0);
	for (size_t i = 0; i < mob->getParentGUIDs().size(); ++i) {
		const auto &parent_guid = mob->getParentGUIDs()[i];
		lua_pushlstring(L, parent_guid.data(), parent_guid.size());
		lua_rawseti(L, -2, i + 1);
	}
	lua_setfield(L, result, "parent_guids");
	lua_pushboolean(L, mob->isWild());
	lua_setfield(L, result, "wild");
	lua_pushinteger(L, mob->getWildAge());
	lua_setfield(L, result, "wild_age");
	lua_pushinteger(L, mob->getWildDespawnTimer());
	lua_setfield(L, result, "wild_despawn_timer");
	lua_pushinteger(L, mob->getDistanceTier());
	lua_setfield(L, result, "distance_tier");
	pushFloatPos(L, mob->getBasePosition());
	lua_setfield(L, result, "position");
	const std::string target = mob->getSelectedTarget();
	lua_pushlstring(L, target.data(), target.size());
	lua_setfield(L, result, "target");
	if (mob->hasWanderGoal()) {
		pushFloatPos(L, mob->getWanderGoal());
		lua_setfield(L, result, "wander_target");
	}
	lua_pushlstring(L, mob->getLastDecisionFailure().data(),
			mob->getLastDecisionFailure().size());
	lua_setfield(L, result, "last_failure");
	lua_pushnumber(L, mob->getLastHeat());
	lua_setfield(L, result, "heat");
	lua_pushnumber(L, mob->getThermalDamage());
	lua_setfield(L, result, "thermal_exposure");
	lua_pushnumber(L, mob->getNodeContactDamage());
	lua_setfield(L, result, "node_contact_exposure");
	lua_pushnumber(L, mob->getLavaContactElapsed());
	lua_setfield(L, result, "lava_contact_elapsed");
	lua_pushnumber(L, mob->getBreathRemaining());
	lua_setfield(L, result, "breath_remaining");
	lua_pushboolean(L, mob->isSeekingAir());
	lua_setfield(L, result, "seeking_air");
	lua_pushnumber(L, mob->getWaterImmersion());
	lua_setfield(L, result, "water_immersion");
	lua_pushboolean(L, mob->hasWaterImmersionSample());
	lua_setfield(L, result, "water_immersion_available");
	lua_pushboolean(L, mob->isSeekingWater());
	lua_setfield(L, result, "seeking_water");
	lua_pushnumber(L, mob->getGrowthScale());
	lua_setfield(L, result, "growth_scale");
	lua_pushnumber(L, mob->getGrowthAge());
	lua_setfield(L, result, "growth_age");
	lua_pushnumber(L, mob->getGrowthDuration());
	lua_setfield(L, result, "growth_duration");
	lua_pushboolean(L, mob->isAdultForMating());
	lua_setfield(L, result, "adult");
	static constexpr const char *genome_traits[] = {
			"size", "speed", "metabolism", "thermal_tolerance", "caution", "herd_range"};
	lua_createtable(L, 0, FM_MOB_GENOME_TRAIT_COUNT);
	const int genome = lua_gettop(L);
	for (std::size_t i = 0; i < FM_MOB_GENOME_TRAIT_COUNT; ++i) {
		const auto trait = static_cast<FmMobGenomeTrait>(i);
		const auto &alleles = mob->getGenome().alleles[i];
		lua_createtable(L, 0, 2);
		lua_pushnumber(L, fm_mob_genome::expression(mob->getGenome(), trait));
		lua_setfield(L, -2, "expression");
		lua_createtable(L, 2, 0);
		lua_pushinteger(L, alleles[0]);
		lua_rawseti(L, -2, 1);
		lua_pushinteger(L, alleles[1]);
		lua_rawseti(L, -2, 2);
		lua_setfield(L, -2, "alleles");
		lua_setfield(L, genome, genome_traits[i]);
	}
	lua_setfield(L, result, "genome");
	lua_pushlstring(L, mob->getFaction().data(), mob->getFaction().size());
	lua_setfield(L, result, "faction");
	lua_createtable(L, mob->getGroups().size(), 0);
	for (size_t i = 0; i < mob->getGroups().size(); ++i) {
		const std::string &group = mob->getGroups()[i];
		lua_pushlstring(L, group.data(), group.size());
		lua_rawseti(L, -2, i + 1);
	}
	lua_setfield(L, result, "groups");
	lua_pushnumber(L, mob->getInstanceVisualScale());
	lua_setfield(L, result, "instance_visual_scale");
	lua_pushboolean(L, mob->getInstanceCollisionScaling());
	lua_setfield(L, result, "scale_collisionbox");
	push_v3pos(L, mob->getHomePosition());
	lua_setfield(L, result, "home");
	lua_pushboolean(L, mob->isHomeDen());
	lua_setfield(L, result, "home_is_den");
	static const char *goal_names[] = {"flee", "food", "return_home", "wander"};
	lua_newtable(L);
	const int scores = lua_gettop(L);
	for (size_t i = 0; i < 4; ++i) {
		lua_pushnumber(L, mob->getGoalScores()[i]);
		lua_setfield(L, scores, goal_names[i]);
	}
	lua_setfield(L, result, "scores");
	lua_newtable(L);
	const int candidates = lua_gettop(L);
	for (size_t i = 0; i < 4; ++i) {
		lua_newtable(L);
		const int candidate = lua_gettop(L);
		lua_pushboolean(L, mob->getGoalEvaluated()[i]);
		lua_setfield(L, candidate, "evaluated");
		lua_pushboolean(L, mob->getGoalEligible()[i]);
		lua_setfield(L, candidate, "eligible");
		lua_pushnumber(L, mob->getGoalScores()[i]);
		lua_setfield(L, candidate, "score");
		const auto &reason = mob->getGoalReasons()[i];
		lua_pushlstring(L, reason.data(), reason.size());
		lua_setfield(L, candidate, "reason");
		lua_setfield(L, candidates, goal_names[i]);
	}
	lua_setfield(L, result, "goal_candidates");
	return 1;
}

int ModApiFmMob::l_has_native_mob_species_near(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	double center[3];
	const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 1, axes[i]);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			throw LuaError(
					"has_native_mob_species_near: position must contain numeric x, y, z");
		}
		center[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(center[i]) ||
				std::abs(center[i]) > fm_mob_limits::max_position_nodes)
			throw LuaError("has_native_mob_species_near: position is out of range");
	}
	luaL_checktype(L, 2, LUA_TTABLE);
	const size_t species_count = lua_objlen(L, 2);
	if (species_count == 0 || species_count > 16)
		throw LuaError(
				"has_native_mob_species_near: species list must contain 1 to 16 names");
	std::unordered_set<std::string> species;
	for (size_t i = 1; i <= species_count; ++i) {
		lua_rawgeti(L, 2, i);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			throw LuaError("has_native_mob_species_near: species names must be strings");
		}
		const std::string name = lua_tostring(L, -1);
		lua_pop(L, 1);
		if (name.empty() || name.size() > 128 || name.find(':') == std::string::npos ||
				!species.insert(name).second)
			throw LuaError("has_native_mob_species_near: invalid species name");
	}
	const double radius = luaL_checknumber(L, 3);
	const lua_Integer minimum = luaL_checkinteger(L, 4);
	if (!std::isfinite(radius) || radius < 1.0 || radius > 64.0 || minimum < 1 ||
			minimum > 128)
		throw LuaError("has_native_mob_species_near: radius or count is out of range");
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t found = 0;
	const v3opos_t center_position(center[0] * BS, center[1] * BS, center[2] * BS);
	auto &population = env->getMobEnvironment().getMobPopulationIndex();
	const auto reached_minimum = [&]() {
		return found >= static_cast<std::size_t>(minimum);
	};
	const bool found_active = population.visitActiveSpeciesNear(
			species, center_position, static_cast<float>(radius * BS), [&](u16 id) {
				auto *mob = dynamic_cast<FmMobSAO *>(env->getActiveObject(id));
				if (!mob || mob->isGone() || mob->getHP() <= 0)
					return false;
				++found;
				return reached_minimum();
			});
	if (found_active) {
		lua_pushboolean(L, true);
		return 1;
	}
	population.refresh(env->getServerMap());
	const bool found_stored = population.visitStoredSpeciesNear(env->getServerMap(),
			species, center_position, static_cast<float>(radius * BS),
			[&](const std::string &, const v3opos_t &) {
				++found;
				return reached_minimum();
			});
	lua_pushboolean(L, found_stored);
	return 1;
}

int ModApiFmMob::l_count_native_mob_species_near(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	double center[3];
	const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 1, axes[i]);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			throw LuaError(
					"count_native_mob_species_near: position must contain numeric x, y, z");
		}
		center[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(center[i]) ||
				std::abs(center[i]) > fm_mob_limits::max_position_nodes)
			throw LuaError("count_native_mob_species_near: position is out of range");
	}
	const std::string species = readParam<std::string>(L, 2);
	if (species.empty() || species.size() > 128 || species.find(':') == std::string::npos)
		throw LuaError("count_native_mob_species_near: invalid species name");
	const double radius = luaL_checknumber(L, 3);
	if (!std::isfinite(radius) || radius < 1.0 || radius > 128.0)
		throw LuaError("count_native_mob_species_near: radius is out of range");
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t center_position(center[0] * BS, center[1] * BS, center[2] * BS);
	auto &population = env->getMobEnvironment().getMobPopulationIndex();
	const auto counts = population.countActiveSpecies(species, center_position,
			static_cast<float>(radius * BS), 0.0f,
			nodeBlockPosition(oposToPos(center_position, BS)));
	lua_pushinteger(L, static_cast<lua_Integer>(counts.region));
	return 1;
}

int ModApiFmMob::l_find_native_mob_by_guid(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const std::string guid = readParam<std::string>(L, 1);
	if (!env || guid.empty() || guid.size() > 128) {
		lua_pushnil(L);
		return 1;
	}
	const auto [match_count, match_id] =
			env->getMobEnvironment().getMobPopulationIndex().activeGuidMatch(guid);
	if (match_count != 1) {
		lua_pushnil(L);
		return 1;
	}
	auto *match = dynamic_cast<FmMobSAO *>(env->getActiveObject(match_id));
	if (!match || match->isGone() || match->getGUID() != guid) {
		lua_pushnil(L);
		return 1;
	}
	ObjectRef::create(L, match);
	return 1;
}

int ModApiFmMob::l_find_native_mob_by_legacy_source_guid(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	const std::string guid = readParam<std::string>(L, 1);
	if (!env || guid.empty() || guid.size() > 128) {
		lua_pushnil(L);
		return 1;
	}
	const auto [match_count, match_id] =
			env->getMobEnvironment().getMobPopulationIndex().activeLegacySourceGUIDMatch(
					guid);
	if (match_count != 1) {
		lua_pushnil(L);
		return 1;
	}
	auto *match = dynamic_cast<FmMobSAO *>(env->getActiveObject(match_id));
	if (!match || match->isGone() || match->getLegacySourceGUID() != guid) {
		lua_pushnil(L);
		return 1;
	}
	ObjectRef::create(L, match);
	return 1;
}
