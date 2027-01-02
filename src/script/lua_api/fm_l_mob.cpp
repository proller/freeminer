// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_common.h"

bool nativeMobAcceptsStack(FmMobSAO *mob, const ItemStack &stack)
{
	return mob && mob->matchesFoodDiet(stack);
}

void ScriptApiFmMob::fm_mob_GetInstance(lua_State *L, u16 id)
{
	const auto found = m_native_instance_refs.find(id);
	if (found != m_native_instance_refs.end()) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, found->second);
		if (lua_istable(L, -1))
			return;
		lua_pop(L, 1);
		luaL_unref(L, LUA_REGISTRYINDEX, found->second);
		m_native_instance_refs.erase(found);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mobs");
	lua_rawgeti(L, -1, id);
	lua_remove(L, -2); // native_mobs
	lua_remove(L, -2); // core
}

bool ScriptApiFmMob::fm_mob_Add(u16 id, const std::string &name, bool *has_lua_instance)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	if (has_lua_instance)
		*has_lua_instance = false;

	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "registered_native_mobs");
	lua_pushlstring(L, name.data(), name.size());
	lua_gettable(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 3);
		return false;
	}
	const int definition = lua_gettop(L);
	auto callback_cache = m_native_instance_callback_cache.find(name);
	if (has_lua_instance && callback_cache != m_native_instance_callback_cache.end() &&
			!callback_cache->second.has_lua_instance_callbacks) {
		lua_pop(L, 3); // definition, registered definitions, core
		return true;
	}

	lua_newtable(L);
	lua_newtable(L);
	lua_pushvalue(L, definition);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, -2);
	const int instance = lua_gettop(L);
	lua_pushlstring(L, name.data(), name.size());
	lua_setfield(L, instance, "name");
	push_objectRef(L, id);
	lua_setfield(L, instance, "object");

	lua_getfield(L, core, "native_mobs");
	lua_pushinteger(L, id);
	lua_pushvalue(L, instance);
	lua_settable(L, -3);
	lua_pushvalue(L, instance);
	const int instance_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const auto old_instance = m_native_instance_refs.find(id);
	if (old_instance != m_native_instance_refs.end())
		luaL_unref(L, LUA_REGISTRYINDEX, old_instance->second);
	m_native_instance_refs.insert_or_assign(id, instance_ref);
	lua_pop(L, 5); // native_mobs, instance, definition, registry, core
	if (has_lua_instance)
		*has_lua_instance = true;
	return true;
}

void ScriptApiFmMob::fm_mob_GetProperties(
		u16 id, ServerActiveObject *self, ObjectProperties *prop, const std::string &name)
{
	SCRIPTAPI_PRECHECKHEADER
	bool registration_closed = false;
	if (!name.empty()) {
		auto cached = m_native_properties_cache.find(name);
		if (cached != m_native_properties_cache.end()) {
			*prop = cached->second;
			if (prop->hp_max < self->getHP()) {
				PlayerHPChangeReason reason(PlayerHPChangeReason::SET_HP_MAX);
				self->setHP(prop->hp_max, reason);
			}
			return;
		}
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "native_mob_registration_closed");
		registration_closed = lua_toboolean(L, -1);
		lua_pop(L, 2);
	}

	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	prop->hp_max = 10;
	lua_getfield(L, -1, "initial_properties");
	if (lua_istable(L, -1)) {
		read_object_properties(L, -1, self, prop, getGameDef()->idef());
		if (registration_closed && !name.empty())
			m_native_properties_cache.insert_or_assign(name, *prop);
	}
	lua_pop(L, 2);
}

void ScriptApiFmMob::fm_mob_GetDefinition(u16 id, FmMobDefinition *definition)
{
	SCRIPTAPI_PRECHECKHEADER

	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "name");
	const std::string name = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	lua_pop(L, 1);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_registration_closed");
	const bool registration_closed = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (!registration_closed)
		m_native_definition_cache.clear();
	readMobInstanceCallbacks(L, instance, definition);
	if (registration_closed && !name.empty()) {
		auto cached = m_native_definition_cache.find(name);
		if (cached != m_native_definition_cache.end()) {
			const bool has_lua_instance_callbacks =
					definition->has_lua_instance_callbacks;
			const bool has_can_breed_callback = definition->has_can_breed_callback;
			const bool has_can_follow_player_callback =
					definition->has_can_follow_player_callback;
			const bool has_on_eat_callback = definition->has_on_eat_callback;
			const bool has_on_activate_callback = definition->has_on_activate_callback;
			const bool has_on_deactivate_callback =
					definition->has_on_deactivate_callback;
			const bool has_on_punch_callback = definition->has_on_punch_callback;
			const bool has_on_rightclick_callback =
					definition->has_on_rightclick_callback;
			const bool has_on_death_callback = definition->has_on_death_callback;
			const bool has_get_staticdata_callback =
					definition->has_get_staticdata_callback;
			const bool has_hunt_player_callback = definition->has_hunt_player_callback;
			const bool has_can_hunt_lua_callback = definition->has_can_hunt_lua_callback;
			const bool has_alarm_callback = definition->has_alarm_callback;
			const bool has_hunt_warning_callback = definition->has_hunt_warning_callback;
			*definition = *cached->second;
			definition->has_lua_instance_callbacks = has_lua_instance_callbacks;
			definition->has_can_breed_callback = has_can_breed_callback;
			definition->has_can_follow_player_callback = has_can_follow_player_callback;
			definition->has_on_eat_callback = has_on_eat_callback;
			definition->has_on_activate_callback = has_on_activate_callback;
			definition->has_on_deactivate_callback = has_on_deactivate_callback;
			definition->has_on_punch_callback = has_on_punch_callback;
			definition->has_on_rightclick_callback = has_on_rightclick_callback;
			definition->has_on_death_callback = has_on_death_callback;
			definition->has_get_staticdata_callback = has_get_staticdata_callback;
			definition->has_hunt_player_callback = has_hunt_player_callback;
			definition->has_can_hunt_lua_callback = has_can_hunt_lua_callback;
			definition->has_alarm_callback = has_alarm_callback;
			definition->has_hunt_warning_callback = has_hunt_warning_callback;
			lua_pop(L, 1);
			return;
		}
	}
	auto readBool = [L, instance](const char *field, bool &value) {
		lua_getfield(L, instance, field);
		if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
			throw LuaError(
					std::string("Native mob field '") + field + "' must be boolean");
		if (!lua_isnil(L, -1))
			value = lua_toboolean(L, -1);
		lua_pop(L, 1);
	};
	getstringfield(L, instance, "behavior", definition->behavior);
	getstringfield(L, instance, "brain_mode", definition->brain_mode);
	getstringfield(L, instance, "brain_schema", definition->brain_schema);
	getstringfield(L, instance, "brain_model", definition->brain_model);
	{
		bool inherit = definition->brain_inherit;
		readBool("brain_inherit", inherit);
		definition->brain_inherit = inherit;
	}
	int brain_mutation_chance = static_cast<int>(definition->brain_mutation_chance);
	lua_getfield(L, instance, "brain_mutation_chance");
	if (!lua_isnil(L, -1)) {
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : -1.0;
		if (!std::isfinite(value) || value < 0.0 || value > 1000.0 ||
				value != std::floor(value))
			throw LuaError(
					"Native mob brain_mutation_chance must be an integer from 0 through 1000");
		brain_mutation_chance = static_cast<int>(value);
	}
	lua_pop(L, 1);
	definition->brain_mutation_chance = static_cast<unsigned int>(brain_mutation_chance);
	getstringfield(L, instance, "faction", definition->faction);
	getfloatfield(L, instance, "walk_speed", definition->walk_speed);
	getfloatfield(L, instance, "run_speed", definition->run_speed);
	getfloatfield(L, instance, "avoid_soft_cost", definition->avoid_soft_cost);
	getfloatfield(L, instance, "avoid_radius", definition->avoid_radius);
	getfloatfield(L, instance, "avoid_cost", definition->avoid_cost);
	getfloatfield(L, instance, "avoid_flee_radius", definition->avoid_flee_radius);
	getfloatfield(L, instance, "jump_height", definition->jump_height);
	getfloatfield(L, instance, "drop_height", definition->drop_height);
	getfloatfield(L, instance, "flight_distance", definition->flight_distance);
	getfloatfield(L, instance, "flight_duration", definition->flight_duration);
	getfloatfield(L, instance, "flight_cooldown", definition->flight_cooldown);
	getfloatfield(L, instance, "decision_interval", definition->decision_interval);
	getfloatfield(L, instance, "sensing_radius", definition->sensing_radius);
	getfloatfield(L, instance, "home_radius", definition->home_radius);
	getboolfield(L, instance, "activity_time_enabled", definition->activity_time_enabled);
	getfloatfield(L, instance, "activity_time_start", definition->activity_time_start);
	getfloatfield(L, instance, "activity_time_end", definition->activity_time_end);
	getfloatfield(
			L, instance, "activity_time_variation", definition->activity_time_variation);
	getfloatfield(L, instance, "home_rest_hot_above", definition->home_rest_hot_above);
	getfloatfield(L, instance, "roost_time_start", definition->roost_time_start);
	getfloatfield(L, instance, "roost_time_end", definition->roost_time_end);
	getfloatfield(L, instance, "roost_time_variation", definition->roost_time_variation);
	getfloatfield(
			L, instance, "roost_animation_start", definition->roost_animation_start);
	getfloatfield(L, instance, "roost_animation_end", definition->roost_animation_end);
	getfloatfield(L, instance, "roost_animation_fps", definition->roost_animation_fps);
	getfloatfield(
			L, instance, "parent_follow_distance", definition->parent_follow_distance);
	getfloatfield(L, instance, "follow_radius", definition->follow_radius);
	getfloatfield(L, instance, "follow_distance", definition->follow_distance);
	getfloatfield(L, instance, "follow_switch_margin", definition->follow_switch_margin);
	getfloatfield(L, instance, "follow_target_dwell_seconds",
			definition->follow_target_dwell_seconds);
	getfloatfield(L, instance, "den_search_radius", definition->den_search_radius);
	getfloatfield(L, instance, "den_search_interval", definition->den_search_interval);
	getfloatfield(L, instance, "den_roof_distance", definition->den_roof_distance);
	getstringfield(L, instance, "den_required_group", definition->den_required_group);
	getboolfield(L, instance, "den_require_dark", definition->den_require_dark);
	getfloatfield(L, instance, "den_cache_radius", definition->den_cache_radius);
	getfloatfield(L, instance, "den_collect_fraction", definition->den_collect_fraction);
	getintfield(L, instance, "den_cache_capacity", definition->den_cache_capacity);
	getfloatfield(L, instance, "herd_strength", definition->herd_strength);
	getfloatfield(
			L, instance, "juvenile_herd_strength", definition->juvenile_herd_strength);
	getfloatfield(L, instance, "herd_radius", definition->herd_radius);
	getfloatfield(L, instance, "herd_vertical_radius", definition->herd_vertical_radius);
	getfloatfield(L, instance, "herd_spacing", definition->herd_spacing);
	getfloatfield(L, instance, "food_radius", definition->food_radius);
	getfloatfield(L, instance, "food_hunger", definition->food_hunger);
	getfloatfield(L, instance, "food_interval", definition->food_interval);
	getfloatfield(L, instance, "food_handle_seconds", definition->food_handle_seconds);
	int food_node_level_step = 0;
	getintfield(L, instance, "food_node_level_step", food_node_level_step);
	if (food_node_level_step < 0 || food_node_level_step > 255)
		throw LuaError("Native mob field 'food_node_level_step' is invalid");
	definition->food_node_level_step = static_cast<uint8_t>(food_node_level_step);
	getfloatfield(L, instance, "food_seek_fraction", definition->food_seek_fraction);
	getfloatfield(L, instance, "food_hp", definition->food_hp);
	getfloatfield(L, instance, "hunger_max", definition->hunger_max);
	getfloatfield(L, instance, "hunger_initial", definition->hunger_initial);
	getfloatfield(L, instance, "hunger_drain", definition->hunger_drain);
	getfloatfield(L, instance, "water_max", definition->water_max);
	getfloatfield(L, instance, "water_initial", definition->water_initial);
	getfloatfield(L, instance, "water_drain", definition->water_drain);
	getfloatfield(L, instance, "water_drink_amount", definition->water_drink_amount);
	getfloatfield(L, instance, "water_damage", definition->water_damage);
	getfloatfield(L, instance, "water_damage_start_fraction",
			definition->water_damage_start_fraction);
	getfloatfield(L, instance, "water_seek_fraction", definition->water_seek_fraction);
	getfloatfield(L, instance, "water_seek_radius", definition->water_seek_radius);
	getfloatfield(L, instance, "water_min_quality", definition->water_min_quality);
	getfloatfield(L, instance, "starvation_damage", definition->starvation_damage);
	getfloatfield(L, instance, "flee_radius", definition->flee_radius);
	getfloatfield(L, instance, "flee_exit_radius", definition->flee_exit_radius);
	getfloatfield(L, instance, "flee_memory", definition->flee_memory);
	getfloatfield(L, instance, "hearing_radius", definition->hearing_radius);
	getfloatfield(
			L, instance, "footstep_hearing_radius", definition->footstep_hearing_radius);
	getfloatfield(L, instance, "footstep_threshold", definition->footstep_threshold);
	getfloatfield(L, instance, "alarm_radius", definition->alarm_radius);
	getfloatfield(L, instance, "alarm_strength", definition->alarm_strength);
	getfloatfield(L, instance, "alarm_threshold", definition->alarm_threshold);
	getfloatfield(L, instance, "alarm_interval", definition->alarm_interval);
	getfloatfield(L, instance, "alarm_impact_speed", definition->alarm_impact_speed);
	getfloatfield(L, instance, "hunt_radius", definition->hunt_radius);
	getfloatfield(L, instance, "hunt_reach", definition->hunt_reach);
	getfloatfield(L, instance, "hunt_cover_distance", definition->hunt_cover_distance);
	getfloatfield(L, instance, "hunt_damage", definition->hunt_damage);
	getfloatfield(L, instance, "hunt_interval", definition->hunt_interval);
	getfloatfield(L, instance, "hunt_duration", definition->hunt_duration);
	getfloatfield(L, instance, "hunt_warning_seconds", definition->hunt_warning_seconds);
	getfloatfield(
			L, instance, "hunt_withdraw_seconds", definition->hunt_withdraw_seconds);
	getfloatfield(
			L, instance, "hunt_recovery_below_hp", definition->hunt_recovery_below_hp);
	getfloatfield(
			L, instance, "hunt_recovery_seconds", definition->hunt_recovery_seconds);
	getfloatfield(L, instance, "hunt_recovery_heal", definition->hunt_recovery_heal);
	getfloatfield(L, instance, "hunt_leash", definition->hunt_leash);
	getfloatfield(
			L, instance, "hunt_territory_radius", definition->hunt_territory_radius);
	getfloatfield(L, instance, "hunt_time_min", definition->hunt_time_min);
	getfloatfield(L, instance, "hunt_time_max", definition->hunt_time_max);
	getboolfield(L, instance, "hunt_when_satiated", definition->hunt_when_satiated);
	getboolfield(L, instance, "assist_allies", definition->assist_allies);
	getfloatfield(L, instance, "assist_radius", definition->assist_radius);
	getboolfield(L, instance, "defend_allies", definition->defend_allies);
	getfloatfield(L, instance, "defend_radius", definition->defend_radius);
	getboolfield(L, instance, "return_home_outside_hunt_time",
			definition->return_home_outside_hunt_time);
	getboolfield(
			L, instance, "return_home_at_hunt_end", definition->return_home_at_hunt_end);
	getfloatfield(L, instance, "retaliation_seconds", definition->retaliation_seconds);
	getfloatfield(
			L, instance, "attacker_memory_seconds", definition->attacker_memory_seconds);
	getfloatfield(
			L, instance, "attacker_memory_radius", definition->attacker_memory_radius);
	getfloatfield(
			L, instance, "hazard_memory_seconds", definition->hazard_memory_seconds);
	getfloatfield(L, instance, "hazard_memory_radius", definition->hazard_memory_radius);
	getfloatfield(L, instance, "hazard_avoid_radius", definition->hazard_avoid_radius);
	getfloatfield(L, instance, "hazard_avoid_cost", definition->hazard_avoid_cost);
	getfloatfield(L, instance, "weight", definition->weight);
	getfloatfield(L, instance, "fall_damage_speed", definition->fall_damage_speed);
	getfloatfield(
			L, instance, "fall_damage_per_speed", definition->fall_damage_per_speed);
	getfloatfield(L, instance, "fall_damage_shallow_water_factor",
			definition->fall_damage_shallow_water_factor);
	getfloatfield(L, instance, "fall_damage_deep_water_factor",
			definition->fall_damage_deep_water_factor);
	getfloatfield(L, instance, "fall_damage_deep_water_depth",
			definition->fall_damage_deep_water_depth);
	getfloatfield(L, instance, "cold_damage_rate", definition->cold_damage_rate);
	getfloatfield(L, instance, "cold_below", definition->cold_below);
	getfloatfield(L, instance, "hot_damage_rate", definition->hot_damage_rate);
	getfloatfield(L, instance, "hot_above", definition->hot_above);
	getfloatfield(L, instance, "lava_heat_floor", definition->lava_heat_floor);
	getfloatfield(L, instance, "lava_contact_grace", definition->lava_contact_grace);
	getfloatfield(L, instance, "lava_habitat_radius", definition->lava_habitat_radius);
	getfloatfield(
			L, instance, "water_cold_damage_rate", definition->water_cold_damage_rate);
	getfloatfield(L, instance, "water_cold_below", definition->water_cold_below);
	getfloatfield(
			L, instance, "water_hot_damage_rate", definition->water_hot_damage_rate);
	getfloatfield(L, instance, "water_hot_above", definition->water_hot_above);
	getfloatfield(L, instance, "water_heat_offset", definition->water_heat_offset);
	getfloatfield(L, instance, "water_depth_heat_per_node",
			definition->water_depth_heat_per_node);
	getfloatfield(L, instance, "water_depth_seek_min", definition->water_depth_seek_min);
	getfloatfield(L, instance, "water_depth_seek_max", definition->water_depth_seek_max);
	getfloatfield(L, instance, "out_of_water_grace", definition->out_of_water_grace);
	getfloatfield(L, instance, "out_of_water_damage", definition->out_of_water_damage);
	getfloatfield(L, instance, "breath_max", definition->breath_max);
	getfloatfield(L, instance, "breath_drain", definition->breath_drain);
	getfloatfield(L, instance, "breath_recovery", definition->breath_recovery);
	getfloatfield(L, instance, "drowning_damage", definition->drowning_damage);
	getboolfield(L, instance, "breathes_in_air", definition->breathes_in_air);
	getboolfield(L, instance, "breathes_in_water", definition->breathes_in_water);
	getboolfield(L, instance, "contact_damage_immune", definition->contact_damage_immune);
	getfloatfield(
			L, instance, "comfort_min_temperature", definition->comfort_min_temperature);
	getfloatfield(
			L, instance, "comfort_max_temperature", definition->comfort_max_temperature);
	getfloatfield(L, instance, "comfort_seek_delay", definition->comfort_seek_delay);
	getfloatfield(
			L, instance, "comfort_dwell_seconds", definition->comfort_dwell_seconds);
	getfloatfield(
			L, instance, "comfort_return_margin", definition->comfort_return_margin);
	getfloatfield(L, instance, "spawn_weight", definition->spawn_weight);
	getfloatfield(L, instance, "level_hp_multiplier", definition->level_hp_multiplier);
	getfloatfield(
			L, instance, "level_speed_multiplier", definition->level_speed_multiplier);
	getfloatfield(L, instance, "knockback_scale", definition->knockback_scale);
	getfloatfield(L, instance, "growth_seconds", definition->growth_seconds);
	getfloatfield(L, instance, "growth_initial_scale", definition->growth_initial_scale);
	getfloatfield(L, instance, "animation_idle_start", definition->animation_idle_start);
	getfloatfield(L, instance, "animation_idle_end", definition->animation_idle_end);
	getfloatfield(L, instance, "animation_idle_fps", definition->animation_idle_fps);
	getfloatfield(L, instance, "animation_walk_start", definition->animation_walk_start);
	getfloatfield(L, instance, "animation_walk_end", definition->animation_walk_end);
	getfloatfield(L, instance, "animation_walk_fps", definition->animation_walk_fps);
	getfloatfield(L, instance, "animation_run_start", definition->animation_run_start);
	getfloatfield(L, instance, "animation_run_end", definition->animation_run_end);
	getfloatfield(L, instance, "animation_run_fps", definition->animation_run_fps);
	getfloatfield(
			L, instance, "animation_flight_start", definition->animation_flight_start);
	getfloatfield(L, instance, "animation_flight_end", definition->animation_flight_end);
	getfloatfield(L, instance, "animation_flight_fps", definition->animation_flight_fps);
	getfloatfield(
			L, instance, "animation_attack_start", definition->animation_attack_start);
	getfloatfield(L, instance, "animation_attack_end", definition->animation_attack_end);
	getfloatfield(L, instance, "animation_attack_fps", definition->animation_attack_fps);
	getfloatfield(L, instance, "animation_attack_duration",
			definition->animation_attack_duration);
	getfloatfield(
			L, instance, "animation_sleep_start", definition->animation_sleep_start);
	getfloatfield(L, instance, "animation_sleep_end", definition->animation_sleep_end);
	getfloatfield(L, instance, "animation_sleep_fps", definition->animation_sleep_fps);
	getfloatfield(
			L, instance, "spawn_level_persistence", definition->spawn_level_persistence);
	getfloatfield(L, instance, "spawn_min_player_distance",
			definition->spawn_min_player_distance);
	getfloatfield(L, instance, "spawn_max_player_distance",
			definition->spawn_max_player_distance);
	getfloatfield(
			L, instance, "spawn_min_temperature", definition->spawn_min_temperature);
	getfloatfield(
			L, instance, "spawn_max_temperature", definition->spawn_max_temperature);
	getfloatfield(L, instance, "spawn_min_humidity", definition->spawn_min_humidity);
	getfloatfield(L, instance, "spawn_max_humidity", definition->spawn_max_humidity);
	getintfield(L, instance, "spawn_min_light", definition->spawn_min_light);
	getintfield(L, instance, "spawn_max_light", definition->spawn_max_light);
	readMobLevelFields(L, instance, definition);
	int spawn_max_population = static_cast<int>(definition->spawn_max_population);
	int spawn_max_per_block = static_cast<int>(definition->spawn_max_per_block);
	int spawn_max_per_region = static_cast<int>(definition->spawn_max_per_region);
	int spawn_max_category_population =
			static_cast<int>(definition->spawn_max_category_population);
	float spawn_region_radius = definition->spawn_region_radius;
	int managed_max_category_population =
			static_cast<int>(definition->managed_max_category_population);
	getintfield(
			L, instance, "spawn_max_category_population", spawn_max_category_population);
	lua_getfield(L, instance, "spawn_category");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native mob spawn category must be a string");
		definition->spawn_category = lua_tostring(L, -1);
	}
	lua_pop(L, 1);
	lua_getfield(L, instance, "managed_category");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native mob managed category must be a string");
		definition->managed_category = lua_tostring(L, -1);
	}
	lua_pop(L, 1);
	getintfield(L, instance, "managed_max_category_population",
			managed_max_category_population);
	getintfield(L, instance, "spawn_max_population", spawn_max_population);
	getintfield(L, instance, "spawn_max_per_block", spawn_max_per_block);
	getintfield(L, instance, "spawn_max_per_region", spawn_max_per_region);
	getfloatfield(L, instance, "spawn_region_radius", spawn_region_radius);
	if (spawn_max_population < 0 || spawn_max_population > 100000 ||
			spawn_max_per_block < 0 || spawn_max_per_block > 64 ||
			spawn_max_per_region < 0 || spawn_max_per_region > 100000 ||
			spawn_max_category_population < 0 || spawn_max_category_population > 100000 ||
			(definition->spawn_category.empty() !=
					(spawn_max_category_population == 0)) ||
			managed_max_category_population < 0 ||
			managed_max_category_population > 100000 ||
			(definition->managed_category.empty() !=
					(managed_max_category_population == 0)) ||
			!std::isfinite(spawn_region_radius) || spawn_region_radius < 0.0f ||
			spawn_region_radius > 256.0f ||
			((spawn_max_per_region == 0) != (spawn_region_radius == 0.0f))) {
		if ((spawn_max_per_region == 0) != (spawn_region_radius == 0.0f))
			throw LuaError(
					"Native mob instance has inconsistent regional spawn limits: "
					"spawn_max_per_region=" +
					std::to_string(spawn_max_per_region) +
					" and spawn_region_radius=" + std::to_string(spawn_region_radius));
		throw LuaError("Native mob instance spawn population limits are out of range");
	}
	definition->spawn_max_population = spawn_max_population;
	definition->spawn_max_per_block = spawn_max_per_block;
	definition->spawn_max_per_region = spawn_max_per_region;
	definition->spawn_max_category_population = spawn_max_category_population;
	definition->spawn_region_radius = spawn_region_radius;
	definition->managed_max_category_population = managed_max_category_population;

	readBool("wander", definition->wander);
	readBool("feed_on_rightclick", definition->feed_on_rightclick);
	lua_getfield(L, instance, "rightclick_message");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native mob field 'rightclick_message' must be a string");
		definition->rightclick_message = lua_tostring(L, -1);
		if (definition->rightclick_message.size() > 512)
			throw LuaError(
					"Native mob field 'rightclick_message' exceeds 512 characters");
	}
	lua_pop(L, 1);
	lua_getfield(L, instance, "hunt_player_habitat");
	if (!lua_isnil(L, -1)) {
		if (lua_type(L, -1) != LUA_TSTRING)
			throw LuaError("Native mob field 'hunt_player_habitat' must be a string");
		definition->hunt_player_habitat = lua_tostring(L, -1);
		if (definition->hunt_player_habitat != "any" &&
				definition->hunt_player_habitat != "water" &&
				definition->hunt_player_habitat != "lava")
			throw LuaError(
					"Native mob field 'hunt_player_habitat' has an unknown policy");
	}
	lua_pop(L, 1);
	getfloatfield(L, instance, "hunt_player_near_lava_radius",
			definition->hunt_player_near_lava_radius);
	if (!std::isfinite(definition->hunt_player_near_lava_radius) ||
			definition->hunt_player_near_lava_radius < 0.0f ||
			definition->hunt_player_near_lava_radius > 32.0f)
		throw LuaError("Native mob field 'hunt_player_near_lava_radius' is out of range");
	for (const auto &[field, target] : {std::pair<const char *, std::string *>{
												"alarm_sound", &definition->alarm_sound},
				 std::pair<const char *, std::string *>{
						 "hunt_warning_sound", &definition->hunt_warning_sound}}) {
		lua_getfield(L, instance, field);
		if (!lua_isnil(L, -1)) {
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError(
						std::string("Native mob field '") + field + "' must be a string");
			*target = lua_tostring(L, -1);
			if (target->size() > 128)
				throw LuaError(std::string("Native mob field '") + field +
							   "' exceeds 128 characters");
		}
		lua_pop(L, 1);
	}
	getfloatfield(L, instance, "alarm_sound_gain", definition->alarm_sound_gain);
	getfloatfield(L, instance, "alarm_sound_distance", definition->alarm_sound_distance);
	getfloatfield(
			L, instance, "hunt_warning_sound_gain", definition->hunt_warning_sound_gain);
	getfloatfield(L, instance, "hunt_warning_sound_distance",
			definition->hunt_warning_sound_distance);
	if (!std::isfinite(definition->alarm_sound_gain) ||
			definition->alarm_sound_gain < 0.0f || definition->alarm_sound_gain > 5.0f ||
			!std::isfinite(definition->alarm_sound_distance) ||
			definition->alarm_sound_distance < 0.0f ||
			definition->alarm_sound_distance > 256.0f ||
			!std::isfinite(definition->hunt_warning_sound_gain) ||
			definition->hunt_warning_sound_gain < 0.0f ||
			definition->hunt_warning_sound_gain > 5.0f ||
			!std::isfinite(definition->hunt_warning_sound_distance) ||
			definition->hunt_warning_sound_distance < 0.0f ||
			definition->hunt_warning_sound_distance > 256.0f)
		throw LuaError("Native mob sound settings are out of range");
	for (const auto &[field, target] :
			{std::pair<const char *, bool *>{"on_alarm", &definition->has_alarm_callback},
					std::pair<const char *, bool *>{
							"on_hunt_warning", &definition->has_hunt_warning_callback}}) {
		lua_getfield(L, instance, field);
		*target = lua_isfunction(L, -1);
		lua_pop(L, 1);
	}
	readBool("flee_players", definition->flee_players);
	readBool("avoid_players", definition->avoid_players);
	readBool("avoid_hard", definition->avoid_hard);
	readBool("flee_all_native_mobs", definition->flee_all_native_mobs);
	readBool("flee_to_cover", definition->flee_to_cover);
	readBool("flee_to_den", definition->flee_to_den);
	readBool("attacker_memory_flee", definition->attacker_memory_flee);
	readBool("hunt_players", definition->hunt_players);
	{
		lua_getfield(L, instance, "hunt_players_setting");
		if (!lua_isnil(L, -1)) {
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError("Native mob hunt_players_setting must be a string");
			size_t key_length = 0;
			const char *key_text = lua_tolstring(L, -1, &key_length);
			const std::string_view key(key_text, key_length);
			if (key.size() < 4 || key.size() > 96 || key.substr(0, 3) != "fm_" ||
					key.find_first_not_of(
							"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") !=
							std::string_view::npos)
				throw LuaError("Native mob hunt_players_setting is invalid");
			lua_pop(L, 1);
			bool default_value = false;
			lua_getfield(L, instance, "hunt_players_setting_default");
			if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
				throw LuaError("Native mob hunt_players_setting_default must be boolean");
			if (!lua_isnil(L, -1))
				default_value = lua_toboolean(L, -1);
			lua_pop(L, 1);
			definition->hunt_players = default_value;
			if (g_settings)
				g_settings->getBoolNoEx(std::string(key), definition->hunt_players);
		} else {
			lua_pop(L, 1);
		}
	}
	readBool("hunt_shore_pursuit", definition->hunt_shore_pursuit);
	readBool("hunt_requires_line_of_sight", definition->hunt_requires_line_of_sight);
	readBool("follow_players", definition->follow_players);
	readBool("hunt_when_satiated", definition->hunt_when_satiated);
	readBool("return_home_outside_hunt_time", definition->return_home_outside_hunt_time);
	readBool("return_home_at_hunt_end", definition->return_home_at_hunt_end);
	readBool("flee_ignore_visibility", definition->flee_ignore_visibility);
	readBool("alarm_on_impact", definition->alarm_on_impact);
	readBool("swims", definition->swims);
	readBool("amphibious", definition->amphibious);
	readBool("swims_in_lava", definition->swims_in_lava);
	if (definition->swims && definition->amphibious)
		throw LuaError("Native mob cannot set both swims and amphibious");
	definition->fall_damage_enabled = !definition->swims;
	readBool("fall_damage_enabled", definition->fall_damage_enabled);
	readBool("fall_damage_weight_scaling", definition->fall_damage_weight_scaling);
	readBool("breathes_in_air", definition->breathes_in_air);
	readBool("breathes_in_water", definition->breathes_in_water);
	readBool("contact_damage_immune", definition->contact_damage_immune);
	readBool("spawn_requires_dark", definition->spawn_requires_dark);
	readBool("knockback_enabled", definition->knockback_enabled);
	readBool("fall_damage_immune", definition->fall_damage_immune);
	readBool("temperature_seek", definition->temperature_seek);
	readBool("roost_at_home", definition->roost_at_home);
	readBool("roost_hanging", definition->roost_hanging);
	if (definition->behavior == "bird")
		definition->fall_damage_immune = true;

	auto readStringArray = [L, instance](
								   const char *field, std::vector<std::string> &values) {
		lua_getfield(L, instance, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		if (!lua_istable(L, -1))
			throw LuaError(
					std::string("Native mob field '") + field + "' must be a list");
		const int table = lua_gettop(L);
		const size_t count = lua_objlen(L, table);
		const size_t limit = std::string(field) == "flee_lua_entities" ||
											 std::string(field) == "hunt_lua_entities"
									 ? 4096
									 : 64;
		if (count > limit)
			throw LuaError(std::string("Native mob field '") + field + "' exceeds " +
						   std::to_string(limit) + " entries");
		values.clear();
		values.reserve(count);
		for (size_t i = 1; i <= count; ++i) {
			lua_rawgeti(L, table, i);
			if (lua_type(L, -1) != LUA_TSTRING)
				throw LuaError(std::string("Native mob field '") + field +
							   "' entries must be strings");
			values.emplace_back(lua_tostring(L, -1));
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	};
	readStringArray("food_items", definition->food_items);
	readStringArray("death_drops", definition->death_drops);
	readStringArray("npc_name_choices", definition->npc_name_choices);
	for (const std::string &name : definition->npc_name_choices) {
		if (name.empty() || name.size() > 64)
			throw LuaError(
					"Native mob field 'npc_name_choices' contains an invalid name");
	}
	readStringArray("food_nodes", definition->food_nodes);
	readStringArray("food_nodes_top_only", definition->food_nodes_top_only);
	readStringArray("avoid_nodes", definition->avoid_nodes);
	readStringArray("avoid_soft_nodes", definition->avoid_soft_nodes);
	readStringArray("roost_nodes", definition->roost_nodes);
	readStringArray("avoid_species", definition->avoid_species);
	readStringArray("follow_species", definition->follow_species);
	readStringArray("follow_factions", definition->follow_factions);
	readStringArray("follow_groups", definition->follow_groups);
	readStringArray("follow_lua_entities", definition->follow_lua_entities);
	readStringArray("follow_lua_groups", definition->follow_lua_groups);
	readStringArray("herd_factions", definition->herd_factions);
	readStringArray("herd_groups", definition->herd_groups);
	readStringArray("avoid_factions", definition->avoid_factions);
	readStringArray("avoid_groups", definition->avoid_groups);
	readStringArray("avoid_lua_entities", definition->avoid_lua_entities);
	readStringArray("avoid_lua_groups", definition->avoid_lua_groups);
	readStringArray("spawn_nodes", definition->spawn_nodes);
	readStringArray("hunt_species", definition->hunt_species);
	readStringArray("flee_species", definition->flee_species);
	readStringArray("hearing_species", definition->hearing_species);
	readStringArray("hearing_factions", definition->hearing_factions);
	readStringArray("hearing_groups", definition->hearing_groups);
	readStringArray("groups", definition->groups);
	readStringArray("hunt_lua_entities", definition->hunt_lua_entities);
	readStringArray("flee_lua_entities", definition->flee_lua_entities);
	readStringArray("hunt_factions", definition->hunt_factions);
	readStringArray("ally_factions", definition->ally_factions);
	readStringArray("flee_factions", definition->flee_factions);
	readStringArray("hunt_groups", definition->hunt_groups);
	readStringArray("flee_groups", definition->flee_groups);
	readStringArray("hunt_lua_groups", definition->hunt_lua_groups);
	readStringArray("flee_lua_groups", definition->flee_lua_groups);
	lua_getfield(L, instance, "hunt_player_rule");
	if (lua_istable(L, -1)) {
		const int rule = lua_gettop(L);
		auto readRuleNumber = [L, rule](const char *field, double fallback) {
			lua_getfield(L, rule, field);
			double value = fallback;
			if (!lua_isnil(L, -1)) {
				if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
					throw LuaError(std::string("hunt_player_rule.") + field +
								   " must be a finite number");
				value = lua_tonumber(L, -1);
			}
			lua_pop(L, 1);
			return value;
		};
		auto &native_rule = definition->hunt_player_rule;
		const double surface_search = readRuleNumber("surface_search", 0.0);
		const double depth_min = readRuleNumber("depth_min", 0.0);
		const double depth_max = readRuleNumber("depth_max", 512.0);
		const double cover_distance = readRuleNumber("cover_distance", 0.0);
		const double max_light = readRuleNumber("max_light", -1.0);
		if (surface_search < 1.0 || surface_search > 512.0 || depth_min < 0.0 ||
				depth_max < depth_min || depth_max > 512.0 || cover_distance < 0.0 ||
				cover_distance > 512.0 ||
				(max_light != -1.0 && (max_light < 0.0 || max_light > 14.0)))
			throw LuaError("Native mob hunt_player_rule values are out of range");
		native_rule.enabled = true;
		native_rule.surface_search = static_cast<pos_t>(surface_search);
		native_rule.depth_min = static_cast<float>(depth_min);
		native_rule.depth_max = static_cast<float>(depth_max);
		native_rule.cover_distance = static_cast<pos_t>(cover_distance);
		native_rule.max_light = static_cast<int>(max_light);
		lua_getfield(L, rule, "target_light_only");
		if (!lua_isnil(L, -1) && lua_type(L, -1) != LUA_TBOOLEAN)
			throw LuaError("hunt_player_rule.target_light_only must be boolean");
		native_rule.target_light_only = lua_toboolean(L, -1);
		lua_pop(L, 1);
		auto readRuleStrings = [L, rule](const char *field,
									   std::vector<std::string> &values, size_t limit) {
			lua_getfield(L, rule, field);
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				return;
			}
			if (!lua_istable(L, -1) || lua_objlen(L, -1) > limit)
				throw LuaError(std::string("hunt_player_rule.") + field +
							   " must be a bounded string list");
			const int list = lua_gettop(L);
			for (size_t i = 1, count = lua_objlen(L, list); i <= count; ++i) {
				lua_rawgeti(L, list, i);
				if (lua_type(L, -1) != LUA_TSTRING || lua_objlen(L, -1) == 0)
					throw LuaError(std::string("hunt_player_rule.") + field +
								   " entries must be non-empty strings");
				values.emplace_back(lua_tostring(L, -1));
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		};
		readRuleStrings("biomes", native_rule.biomes, 64);
		readRuleStrings("ground_groups", native_rule.ground_groups, 16);
		readRuleStrings("ground_nodes", native_rule.ground_nodes, 16);
	}
	lua_pop(L, 1);
	fm_mob_lua::readMobStatTables(L, instance, definition, "Native mob (active instance)",
			definition->food_seek_fraction);
	readMobReproduction(L, instance, definition, definition->hunger_max,
			"Native mob (active instance)");
	readMobGenome(L, instance, definition, "Native mob (active instance)");
	lua_getfield(L, instance, "food_node_regrowth");
	if (!lua_isnil(L, -1)) {
		if (!lua_istable(L, -1))
			throw LuaError("Native mob field 'food_node_regrowth' must be a table");
		const int regrowth = lua_gettop(L);
		for (lua_pushnil(L); lua_next(L, regrowth); lua_pop(L, 1)) {
			if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING)
				throw LuaError(
						"Native mob field 'food_node_regrowth' entries must be node names");
			definition->food_node_regrowth.emplace_back(
					lua_tostring(L, -2), lua_tostring(L, -1));
			if (definition->food_node_regrowth.size() > 64)
				throw LuaError(
						"Native mob field 'food_node_regrowth' exceeds 64 entries");
		}
	}
	lua_pop(L, 1);

	if (definition->behavior != "wander" && definition->behavior != "rat" &&
			definition->behavior != "cow" && definition->behavior != "bird" &&
			definition->behavior != "npc")
		throw LuaError("Native mob has unknown behavior '" + definition->behavior + "'");
	if ((definition->brain_schema != "fmb1" && definition->brain_schema != "fmb2" &&
				definition->brain_schema != "fmb3") ||
			(definition->brain_mode != "rules" && definition->brain_mode != "shadow" &&
					definition->brain_mode != "active") ||
			(definition->brain_schema == "fmb3" && definition->brain_inherit) ||
			(definition->brain_inherit &&
					(definition->behavior != "rat" || definition->brain_model.empty())) ||
			(definition->brain_mutation_chance > 0 && !definition->brain_inherit) ||
			definition->brain_model.size() > 1024 ||
			definition->brain_model.find('\0') != std::string::npos ||
			!validMobTag(definition->faction, true) || definition->groups.size() > 16 ||
			std::any_of(definition->groups.begin(), definition->groups.end(),
					[](const std::string &group) { return !validMobTag(group, false); }))
		throw LuaError("Native mob has an invalid brain or identity configuration");
	if (!definition->den_required_group.empty() &&
			(!validMobTag(definition->den_required_group, false) ||
					definition->den_search_radius <= 0.0f ||
					definition->behavior != "rat"))
		throw LuaError("Native mob has an invalid den required group");
	auto inRange = [](float value, float min, float max) {
		return std::isfinite(value) && value >= min && value <= max;
	};
	if (!inRange(definition->walk_speed, 0.0f, 16.0f) ||
			!inRange(definition->run_speed, 0.0f, 24.0f) ||
			(definition->run_speed > 0.0f &&
					(definition->walk_speed <= 0.0f ||
							definition->run_speed < definition->walk_speed)) ||
			!inRange(definition->avoid_soft_cost, 0.0f, 8.0f) ||
			!inRange(definition->avoid_radius, 0.0f, 32.0f) ||
			!inRange(definition->follow_radius, 0.0f, 32.0f) ||
			!inRange(definition->follow_distance, 0.5f, 32.0f) ||
			!inRange(definition->follow_switch_margin, 0.0f, 16.0f) ||
			!inRange(definition->follow_target_dwell_seconds, 0.0f, 30.0f) ||
			(definition->follow_radius > 0.0f &&
					(definition->follow_radius <= definition->follow_distance ||
							(definition->follow_species.empty() &&
									definition->follow_factions.empty() &&
									definition->follow_groups.empty() &&
									definition->follow_lua_entities.empty() &&
									definition->follow_lua_groups.empty() &&
									!definition->follow_players))) ||
			!inRange(definition->avoid_cost, 0.0f, 8.0f) ||
			!inRange(definition->avoid_flee_radius, 0.0f, 32.0f) ||
			!inRange(definition->hazard_avoid_radius, 0.0f, 12.0f) ||
			!inRange(definition->hazard_avoid_cost, 0.0f, 8.0f) ||
			(definition->avoid_flee_radius > 0.0f && !definition->avoid_players &&
					definition->avoid_species.empty() &&
					definition->avoid_factions.empty() &&
					definition->avoid_groups.empty() &&
					definition->avoid_lua_entities.empty() &&
					definition->avoid_lua_groups.empty()) ||
			!inRange(definition->jump_height, 0.0f, 4.0f) ||
			(!inRange(definition->drop_height, 0.0f, 64.0f) &&
					definition->drop_height != -1.0f) ||
			!inRange(definition->flight_distance, 0.0f, 32.0f) ||
			!inRange(definition->flight_duration, 0.0f, 10.0f) ||
			!inRange(definition->flight_cooldown, 0.0f, 300.0f) ||
			((definition->flight_distance > 0.0f) !=
					(definition->flight_duration > 0.0f)) ||
			(definition->flight_distance > 0.0f && definition->behavior != "bird") ||
			!inRange(definition->decision_interval, 0.25f, 30.0f) ||
			!inRange(definition->sensing_radius, 0.0f, 32.0f) ||
			!inRange(definition->home_radius, 0.0f, 128.0f) ||
			!inRange(definition->activity_time_start, 0.0f, 23999.0f) ||
			!inRange(definition->activity_time_end, 0.0f, 23999.0f) ||
			!inRange(definition->activity_time_variation, 0.0f, 3000.0f) ||
			!inRange(definition->home_rest_hot_above, 0.0f, 200.0f) ||
			!inRange(definition->roost_time_start, 0.0f, 23999.0f) ||
			!inRange(definition->roost_time_end, 0.0f, 23999.0f) ||
			!inRange(definition->roost_time_variation, 0.0f, 3000.0f) ||
			!inRange(definition->roost_animation_start, 0.0f, 10000.0f) ||
			!inRange(definition->roost_animation_end, 0.0f, 10000.0f) ||
			!inRange(definition->roost_animation_fps, 0.0f, 120.0f) ||
			definition->roost_animation_start > definition->roost_animation_end ||
			(definition->roost_animation_fps > 0.0f &&
					(!definition->roost_at_home || definition->behavior != "bird")) ||
			(definition->roost_at_home && definition->behavior != "bird") ||
			(definition->roost_hanging &&
					(!definition->roost_at_home || definition->behavior != "bird")) ||
			(definition->roost_nodes.size() > 16 ||
					(!definition->roost_nodes.empty() &&
							definition->behavior != "bird")) ||
			!inRange(definition->parent_follow_distance, 0.0f, 32.0f) ||
			!inRange(definition->den_search_radius, 0.0f, 32.0f) ||
			!inRange(definition->den_search_interval, 0.25f, 3600.0f) ||
			!inRange(definition->den_roof_distance, 1.0f, 16.0f) ||
			!inRange(definition->den_cache_radius, 1.0f, 16.0f) ||
			!inRange(definition->den_collect_fraction, 0.0f, 1.0f) ||
			definition->den_cache_capacity < 0 || definition->den_cache_capacity > 32 ||
			(definition->den_search_radius > 0.0f &&
					definition->den_collect_fraction < definition->food_seek_fraction) ||
			(definition->den_search_radius > 0.0f &&
					(definition->behavior != "rat" || definition->home_radius <= 0.0f)) ||
			!inRange(definition->herd_strength, 0.0f, 1.0f) ||
			!inRange(definition->juvenile_herd_strength, -1.0f, 1.0f) ||
			(definition->juvenile_herd_strength >= 0.0f &&
					(definition->growth_seconds <= 0.0f ||
							definition->herd_strength <= 0.0f ||
							definition->juvenile_herd_strength <
									definition->herd_strength)) ||
			!inRange(definition->herd_radius, 1.0f, 32.0f) ||
			!inRange(definition->herd_vertical_radius, 0.5f, 32.0f) ||
			!inRange(definition->herd_spacing, 0.5f, 32.0f) ||
			definition->herd_spacing > definition->herd_radius ||
			!inRange(definition->food_radius, 0.0f, 16.0f) ||
			!inRange(definition->food_hunger, 0.0f, 100.0f) ||
			!inRange(definition->food_interval, 0.0f, 3600.0f) ||
			!inRange(definition->food_handle_seconds, 0.0f, 60.0f) ||
			!inRange(definition->food_seek_fraction, 0.0f, 1.0f) ||
			!inRange(definition->food_hp, 0.0f, 100.0f) ||
			!inRange(definition->hunger_max, 0.0f, 100.0f) ||
			!inRange(definition->hunger_initial, 0.0f, 100.0f) ||
			!inRange(definition->hunger_drain, 0.0f, 100.0f) ||
			!inRange(definition->water_max, 0.0f, 100.0f) ||
			!inRange(definition->water_initial, 0.0f, 100.0f) ||
			!inRange(definition->water_drain, 0.0f, 100.0f) ||
			!inRange(definition->water_drink_amount, 0.0f, 100.0f) ||
			!inRange(definition->water_damage, 0.0f, 100.0f) ||
			!inRange(definition->water_damage_start_fraction, 0.0f, 1.0f) ||
			!inRange(definition->water_seek_fraction, 0.0f, 1.0f) ||
			!inRange(definition->water_seek_radius, 1.0f, 32.0f) ||
			!inRange(definition->water_min_quality, 0.0f, 100.0f) ||
			!inRange(definition->starvation_damage, 0.0f, 100.0f) ||
			!inRange(definition->flee_radius, 0.0f, 32.0f) ||
			!inRange(definition->flee_exit_radius, 0.0f, 32.0f) ||
			(definition->flee_exit_radius > 0.0f &&
					definition->flee_exit_radius < definition->flee_radius) ||
			!inRange(definition->flee_memory, 0.0f, 60.0f) ||
			!inRange(definition->hearing_radius, 0.0f, 64.0f) ||
			!inRange(definition->footstep_hearing_radius, 0.0f, 64.0f) ||
			!inRange(definition->footstep_threshold, 0.0f, 4.0f) ||
			!inRange(definition->alarm_radius, 0.0f, 64.0f) ||
			!inRange(definition->alarm_strength, 0.0f, 4.0f) ||
			!inRange(definition->alarm_threshold, 0.0f, 4.0f) ||
			!inRange(definition->alarm_interval, 0.25f, 60.0f) ||
			!inRange(definition->alarm_impact_speed, 0.0f, 256.0f) ||
			!inRange(definition->hunt_radius, 0.0f, 32.0f) ||
			!inRange(definition->assist_radius, 0.0f, 32.0f) ||
			!inRange(definition->defend_radius, 0.0f, 32.0f) ||
			(definition->assist_allies &&
					(definition->assist_radius <= 0.0f ||
							definition->hunt_damage <= 0.0f ||
							(definition->faction.empty() &&
									definition->ally_factions.empty()) ||
							(definition->hunt_species.empty() &&
									definition->hunt_factions.empty() &&
									definition->hunt_groups.empty() &&
									definition->hunt_lua_entities.empty() &&
									definition->hunt_lua_groups.empty() &&
									!definition->hunt_players))) ||
			(definition->defend_allies &&
					(definition->defend_radius <= 0.0f ||
							definition->hunt_damage <= 0.0f ||
							(definition->faction.empty() &&
									definition->ally_factions.empty()))) ||
			!inRange(definition->hunt_reach, 0.1f, 4.0f) ||
			!inRange(definition->hunt_cover_distance, 0.0f, 16.0f) ||
			!inRange(definition->hunt_damage, 0.0f, 100.0f) ||
			!inRange(definition->hunt_interval, 0.25f, 60.0f) ||
			!inRange(definition->hunt_duration, 1.0f, 300.0f) ||
			!inRange(definition->hunt_warning_seconds, 0.0f, 10.0f) ||
			!inRange(definition->hunt_withdraw_seconds, 0.0f, 30.0f) ||
			!inRange(definition->hunt_recovery_below_hp, 0.0f, 1.0f) ||
			!inRange(definition->hunt_recovery_seconds, 0.0f, 300.0f) ||
			!inRange(definition->hunt_recovery_heal, 0.0f, 100.0f) ||
			!inRange(definition->hunt_leash, 1.0f, 128.0f) ||
			!inRange(definition->hunt_territory_radius, 0.0f, 128.0f) ||
			!inRange(definition->hunt_time_min, -1.0f, 1.0f) ||
			!inRange(definition->hunt_time_max, -1.0f, 1.0f) ||
			((definition->hunt_time_min < 0.0f) != (definition->hunt_time_max < 0.0f)) ||
			(definition->return_home_at_hunt_end && definition->hunt_time_min < 0.0f) ||
			!inRange(definition->retaliation_seconds, 0.0f, 30.0f) ||
			!inRange(definition->attacker_memory_seconds, 0.0f, 3600.0f) ||
			!inRange(definition->attacker_memory_radius, 0.0f, 64.0f) ||
			!inRange(definition->hazard_memory_seconds, 0.0f, 3600.0f) ||
			!inRange(definition->hazard_memory_radius, 0.0f, 32.0f) ||
			!inRange(definition->weight, 0.01f, 10000.0f) ||
			!inRange(definition->fall_damage_speed, 0.0f, 256.0f) ||
			!inRange(definition->fall_damage_per_speed, 0.0f, 100.0f) ||
			!inRange(definition->fall_damage_shallow_water_factor, 0.0f, 1.0f) ||
			!inRange(definition->fall_damage_deep_water_factor, 0.0f, 1.0f) ||
			!inRange(definition->fall_damage_deep_water_depth, 1.0f, 16.0f) ||
			!inRange(definition->cold_damage_rate, 0.0f, 100.0f) ||
			!inRange(definition->hot_damage_rate, 0.0f, 100.0f) ||
			!inRange(definition->lava_heat_floor, -1000.0f, 1000.0f) ||
			!inRange(definition->lava_contact_grace, 0.0f, 60.0f) ||
			!inRange(definition->lava_habitat_radius, 0.0f, 8.0f) ||
			(definition->lava_habitat_radius > 0.0f &&
					(!definition->temperature_seek || definition->swims ||
							definition->amphibious)) ||
			!inRange(definition->water_cold_damage_rate, 0.0f, 100.0f) ||
			!inRange(definition->water_hot_damage_rate, 0.0f, 100.0f) ||
			!inRange(definition->water_cold_below, -1000.0f, 1000.0f) ||
			!inRange(definition->water_hot_above, -1000.0f, 1000.0f) ||
			!inRange(definition->water_heat_offset, -1000.0f, 1000.0f) ||
			!inRange(definition->water_depth_heat_per_node, -20.0f, 20.0f) ||
			!inRange(definition->water_depth_seek_min, 0.0f, 48.0f) ||
			!inRange(definition->water_depth_seek_max, 0.0f, 48.0f) ||
			((definition->water_depth_seek_min > 0.0f ||
					 definition->water_depth_seek_max > 0.0f) &&
					(!(definition->swims || definition->amphibious) ||
							definition->water_depth_seek_min >
									definition->water_depth_seek_max)) ||
			(definition->swims_in_lava && (!definition->swims || definition->amphibious ||
												  !definition->contact_damage_immune)) ||
			(definition->hunt_shore_pursuit &&
					(!definition->swims_in_lava || !definition->hunt_players)) ||
			!inRange(definition->out_of_water_grace, 0.0f, 300.0f) ||
			!inRange(definition->out_of_water_damage, 0.0f, 100.0f) ||
			!inRange(definition->breath_max, 0.0f, 300.0f) ||
			!inRange(definition->breath_drain, 0.0f, 100.0f) ||
			!inRange(definition->breath_recovery, 0.0f, 100.0f) ||
			!inRange(definition->drowning_damage, 0.0f, 100.0f) ||
			!inRange(definition->cold_below, -1000.0f, 1000.0f) ||
			!inRange(definition->hot_above, -1000.0f, 1000.0f) ||
			!inRange(definition->comfort_min_temperature, -1000.0f, 1000.0f) ||
			!inRange(definition->comfort_max_temperature, -1000.0f, 1000.0f) ||
			!inRange(definition->comfort_seek_delay, 0.0f, 300.0f) ||
			!inRange(definition->comfort_dwell_seconds, 0.0f, 300.0f) ||
			!inRange(definition->comfort_return_margin, 0.0f, 100.0f) ||
			(definition->temperature_seek &&
					definition->comfort_min_temperature >=
							definition->comfort_max_temperature) ||
			((definition->water_cold_damage_rate > 0.0f ||
					 definition->water_hot_damage_rate > 0.0f) &&
					definition->water_cold_below >= definition->water_hot_above) ||
			!inRange(definition->spawn_weight, 0.0f, 1000000.0f) ||
			!inRange(definition->level_hp_multiplier, 0.0f, 0.25f) ||
			!inRange(definition->level_speed_multiplier, 0.0f, 0.25f) ||
			!inRange(definition->knockback_scale, 0.0f, 10.0f) ||
			!inRange(definition->growth_seconds, 0.0f, 604800.0f) ||
			!inRange(definition->growth_initial_scale, 0.1f, 1.0f) ||
			(definition->parent_follow_distance > 0.0f &&
					definition->growth_seconds <= 0.0f) ||
			(definition->growth_seconds == 0.0f &&
					definition->growth_initial_scale != 1.0f) ||
			!inRange(definition->animation_idle_start, 0.0f, 10000.0f) ||
			!inRange(definition->animation_idle_end, 0.0f, 10000.0f) ||
			!inRange(definition->animation_idle_fps, 0.0f, 120.0f) ||
			!inRange(definition->animation_walk_start, 0.0f, 10000.0f) ||
			!inRange(definition->animation_walk_end, 0.0f, 10000.0f) ||
			!inRange(definition->animation_walk_fps, 0.0f, 120.0f) ||
			!inRange(definition->animation_run_start, 0.0f, 10000.0f) ||
			!inRange(definition->animation_run_end, 0.0f, 10000.0f) ||
			!inRange(definition->animation_run_fps, 0.0f, 120.0f) ||
			!inRange(definition->animation_flight_start, 0.0f, 10000.0f) ||
			!inRange(definition->animation_flight_end, 0.0f, 10000.0f) ||
			!inRange(definition->animation_flight_fps, 0.0f, 120.0f) ||
			!inRange(definition->animation_attack_start, 0.0f, 10000.0f) ||
			!inRange(definition->animation_attack_end, 0.0f, 10000.0f) ||
			!inRange(definition->animation_attack_fps, 0.0f, 120.0f) ||
			!inRange(definition->animation_attack_duration, 0.0f, 10.0f) ||
			definition->animation_idle_start > definition->animation_idle_end ||
			definition->animation_walk_start > definition->animation_walk_end ||
			definition->animation_run_start > definition->animation_run_end ||
			definition->animation_flight_start > definition->animation_flight_end ||
			definition->animation_attack_start > definition->animation_attack_end ||
			!inRange(definition->animation_sleep_start, 0.0f, 10000.0f) ||
			!inRange(definition->animation_sleep_end, 0.0f, 10000.0f) ||
			!inRange(definition->animation_sleep_fps, 0.0f, 120.0f) ||
			definition->animation_sleep_start > definition->animation_sleep_end ||
			(definition->animation_sleep_fps > 0.0f &&
					(definition->animation_idle_fps <= 0.0f ||
							definition->animation_walk_fps <= 0.0f)) ||
			((definition->animation_attack_fps > 0.0f) !=
					(definition->animation_attack_duration > 0.0f)) ||
			(definition->animation_attack_fps > 0.0f &&
					(definition->animation_idle_fps <= 0.0f ||
							definition->animation_walk_fps <= 0.0f)) ||
			((definition->animation_idle_fps > 0.0f) !=
					(definition->animation_walk_fps > 0.0f)) ||
			!inRange(definition->spawn_level_persistence, 0.0f, 1.0f) ||
			!inRange(definition->spawn_min_player_distance, 0.0f, 256.0f) ||
			!inRange(definition->spawn_max_player_distance, 0.0f, 256.0f) ||
			!inRange(definition->spawn_min_temperature, -32768.0f, 32767.0f) ||
			!inRange(definition->spawn_max_temperature, -32768.0f, 32767.0f) ||
			!inRange(definition->spawn_min_humidity, 0.0f, 100.0f) ||
			!inRange(definition->spawn_max_humidity, 0.0f, 100.0f) ||
			definition->hunger_initial > definition->hunger_max ||
			definition->water_initial > definition->water_max ||
			definition->spawn_min_player_distance >
					definition->spawn_max_player_distance ||
			definition->spawn_min_temperature > definition->spawn_max_temperature ||
			definition->spawn_min_humidity > definition->spawn_max_humidity ||
			definition->spawn_min_light < 0 || definition->spawn_min_light > 15 ||
			definition->spawn_max_light < definition->spawn_min_light ||
			definition->spawn_max_light > 15 || definition->spawn_min_level < 0 ||
			definition->spawn_max_level < definition->spawn_min_level ||
			definition->spawn_max_level > 65535 || definition->spawn_level_spread < 1 ||
			definition->spawn_level_spread > 10000000 ||
			definition->spawn_level_octaves < 1 || definition->spawn_level_octaves > 8)
		throw LuaError("Native mob definition contains an out-of-range field");
	if ((definition->water_max == 0.0f &&
				(definition->water_initial != 0.0f || definition->water_drain != 0.0f ||
						definition->water_drink_amount != 0.0f ||
						definition->water_damage != 0.0f)) ||
			(definition->water_max > 0.0f &&
					(definition->water_drink_amount <= 0.0f ||
							definition->water_drain <= 0.0f || definition->swims)))
		throw LuaError(
				"Native mob water needs require a land mob, positive drain, and drink amount");
	if ((definition->hunger_max == 0.0f &&
				(definition->hunger_initial != 0.0f || definition->hunger_drain != 0.0f ||
						definition->starvation_damage != 0.0f)) ||
			(definition->cold_damage_rate > 0.0f &&
					!std::isfinite(definition->cold_below)) ||
			(definition->hot_damage_rate > 0.0f && !std::isfinite(definition->hot_above)))
		throw LuaError("Native mob definition has inconsistent optional stats");
	sortMobDefinitionSelectors(definition);
	if (registration_closed && !name.empty()) {
		FmMobDefinition shared_definition = *definition;
		shared_definition.has_lua_instance_callbacks = false;
		shared_definition.has_can_breed_callback = false;
		shared_definition.has_can_follow_player_callback = false;
		shared_definition.has_on_eat_callback = false;
		shared_definition.has_on_activate_callback = false;
		shared_definition.has_on_deactivate_callback = false;
		shared_definition.has_on_punch_callback = false;
		shared_definition.has_on_rightclick_callback = false;
		shared_definition.has_on_death_callback = false;
		shared_definition.has_get_staticdata_callback = false;
		shared_definition.has_hunt_player_callback = false;
		shared_definition.has_can_hunt_lua_callback = false;
		shared_definition.has_alarm_callback = false;
		shared_definition.has_hunt_warning_callback = false;
		m_native_definition_cache.insert_or_assign(name,
				std::make_shared<const FmMobDefinition>(std::move(shared_definition)));
	}
	lua_pop(L, 1); // instance
}

std::shared_ptr<const FmMobDefinition> ScriptApiFmMob::fm_mob_GetSharedDefinition(
		u16 id, const std::string &name, FmMobInstanceCallbacks *callbacks)
{
	SCRIPTAPI_PRECHECKHEADER
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_registration_closed");
	const bool registration_closed = lua_toboolean(L, -1);
	lua_pop(L, 2);
	if (registration_closed && !name.empty()) {
		auto callback_cache = m_native_instance_callback_cache.find(name);
		auto definition_cache = m_native_definition_cache.find(name);
		if (callback_cache != m_native_instance_callback_cache.end() &&
				definition_cache != m_native_definition_cache.end()) {
			if (callbacks)
				*callbacks = callback_cache->second;
			return definition_cache->second;
		}
	}
	FmMobDefinition callback_state;
	const auto cache_callbacks = [&]() {
		FmMobInstanceCallbacks cached_callbacks;
		copyMobInstanceCallbacks(callback_state, &cached_callbacks);
		m_native_instance_callback_cache.insert_or_assign(name, cached_callbacks);
	};
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	const int instance = lua_gettop(L);
	readMobInstanceCallbacks(L, instance, &callback_state);
	copyMobInstanceCallbacks(callback_state, callbacks);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_registration_closed");
	const bool registration_is_closed = lua_toboolean(L, -1);
	lua_pop(L, 2);
	lua_pop(L, 1);
	if (registration_is_closed && !name.empty()) {
		auto cached = m_native_definition_cache.find(name);
		if (cached != m_native_definition_cache.end()) {
			cache_callbacks();
			return cached->second;
		}
	}

	FmMobDefinition definition;
	fm_mob_GetDefinition(id, &definition);
	copyMobInstanceCallbacks(definition, callbacks);
	if (registration_is_closed && !name.empty()) {
		auto cached = m_native_definition_cache.find(name);
		if (cached != m_native_definition_cache.end()) {
			cache_callbacks();
			return cached->second;
		}
		cache_callbacks();
	}
	return std::make_shared<const FmMobDefinition>(std::move(definition));
}

void ScriptApiFmMob::fm_mob_GetQuotaCategoryMaps(
		std::unordered_map<std::string, std::string> *spawn_categories,
		std::unordered_map<std::string, std::string> *managed_categories)
{
	SCRIPTAPI_PRECHECKHEADER
	if (spawn_categories)
		spawn_categories->clear();
	if (managed_categories)
		managed_categories->clear();
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "native_mob_registration_closed");
	const bool registration_closed = lua_toboolean(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, -1, "registered_native_mobs");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 2);
		return;
	}
	const int definitions = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, definitions)) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			const std::string species = lua_tostring(L, -2);
			if (spawn_categories) {
				lua_getfield(L, -1, "spawn_category");
				if (lua_type(L, -1) == LUA_TSTRING) {
					const std::string category = lua_tostring(L, -1);
					if (!category.empty())
						spawn_categories->emplace(species, category);
				}
				lua_pop(L, 1);
			}
			if (managed_categories) {
				lua_getfield(L, -1, "managed_category");
				if (lua_type(L, -1) == LUA_TSTRING) {
					const std::string category = lua_tostring(L, -1);
					if (!category.empty())
						managed_categories->emplace(species, category);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 2);
	if (registration_closed && spawn_categories && managed_categories) {
		if (auto *env = dynamic_cast<ServerEnvironment *>(getEnv())) {
			env->getMobEnvironment().getMobPopulationIndex().cacheSpeciesCategories(
					*spawn_categories, *managed_categories);
		}
	}
}

std::string ScriptApiFmMob::fm_mob_GetStaticdata(u16 id)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(std::string())
	const int error_handler = PUSH_ERROR_HANDLER(L);
	fm_mob_GetInstance(L, id);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return {};
	}
	const int instance = lua_gettop(L);
	lua_getfield(L, instance, "get_staticdata");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 2);
		return {};
	}
	if (!lua_isfunction(L, -1))
		throw LuaError("Native mob get_staticdata must be a function");
	lua_pushvalue(L, instance);
	setOriginFromTable(instance);
	const int status = lua_pcall(L, 1, 1, error_handler);
	if (status != 0) {
		scriptError(status, __FUNCTION__);
		return {};
	}
	std::string result;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t len = 0;
		const char *value = lua_tolstring(L, -1, &len);
		if (len <= 16384)
			result.assign(value, len);
		else
			warningstream << "Native mob static data exceeds 16384 bytes" << std::endl;
	} else if (!lua_isnil(L, -1)) {
		warningstream << "Native mob get_staticdata must return a string or nil"
					  << std::endl;
	}
	return result;
}

bool ScriptApiFmMob::fm_mob_TakeFood(u16 mob_id, u16 item_id, ItemStack *consumed,
		bool *item_empty, bool defer_static_sync)
{
	TRY_SCRIPTAPI_PRECHECKHEADER(false)
	const int error_handler = PUSH_ERROR_HANDLER(L);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv());
	auto *mob = env ? dynamic_cast<FmMobSAO *>(env->getActiveObject(mob_id)) : nullptr;
	if (!mob)
		return false;
	ServerActiveObject *active_object = env->getActiveObject(item_id);
	if (auto *item = dynamic_cast<epixel::ItemSAO *>(active_object)) {
		if (!mob->matchesFoodDiet(item->getItemStack()))
			return false;
		if (!item->takeOneItem(consumed, !defer_static_sync))
			return false;
		*item_empty = item->getItemStack().empty();
		return true;
	}
	auto *lua_item = dynamic_cast<LuaEntitySAO *>(active_object);
	if (!lua_item || lua_item->isGone() || lua_item->getName() != "__builtin:item")
		return false;
	const std::string item_guid = lua_item->getGUID();

	luaentity_get(L, item_id);
	if (!lua_istable(L, -1))
		return false;
	const int item = lua_gettop(L);
	ItemStack stack;
	if (!readLuaItemStack(
				L, item, getGameDef()->idef(), lua_item->getFmWieldItemStack(), &stack) ||
			!mob->matchesFoodDiet(stack))
		return false;

	*consumed = stack.takeItem(1);
	const std::string remaining = stack.getItemString();
	lua_getfield(L, item, "set_item");
	if (!lua_isfunction(L, -1))
		return false;
	lua_pushvalue(L, item);
	lua_pushlstring(L, remaining.data(), remaining.size());
	setOriginFromTable(item);
	const int status = lua_pcall(L, 2, 0, error_handler);
	if (status != 0) {
		scriptError(status, __FUNCTION__);
		return false;
	}
	// A compatible Lua item must actually commit the requested stack change.
	// A set_item override can return successfully without changing the item.
	lua_getfield(L, item, "itemstring");
	if (lua_type(L, -1) != LUA_TSTRING)
		return false;
	ItemStack actual;
	actual.deSerialize(lua_tostring(L, -1), getGameDef()->idef());
	if (actual.getItemString() != remaining)
		return false;
	auto *current = dynamic_cast<LuaEntitySAO *>(env->getActiveObject(item_id));
	const bool same_item =
			current && !current->isGone() && current->getGUID() == item_guid;
	if (!stack.empty() && !same_item)
		return false;
	*item_empty = stack.empty();
	if (!defer_static_sync && same_item)
		env->getMobEnvironment().syncActiveObjectStaticState(current);
	return true;
}
