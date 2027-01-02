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

void ModApiFmMob::Initialize(lua_State *L, int top)
{
	lua_newtable(L);
	lua_setfield(L, top, "registered_native_mobs");
	lua_newtable(L);
	lua_setfield(L, top, "registered_on_native_mob_death");
	lua_newtable(L);
	lua_setfield(L, top, "registered_on_native_mob_deactivate");
	lua_newtable(L);
	lua_setfield(L, top, "registered_on_native_mob_rightclick");
	lua_newtable(L);
	lua_setfield(L, top, "registered_on_native_mob_punch");
	lua_newtable(L);
	lua_setfield(L, top, "native_mobs");
	lua_newtable(L);
	lua_setfield(L, top, "registered_native_mob_spawns");
	lua_newtable(L);
	lua_setfield(L, top, "native_mob_spawn_order");
	lua_pushboolean(L, false);
	lua_setfield(L, top, "native_mob_registration_closed");
	registerFunction(L, "register_native_mob", l_register_native_mob, top);
	registerFunction(L, "register_native_mob_flower", l_register_native_mob_flower, top);
	registerFunction(
			L, "register_on_native_mob_death", l_register_on_native_mob_death, top);
	registerFunction(L, "register_on_native_mob_deactivate",
			l_register_on_native_mob_deactivate, top);
	registerFunction(L, "register_on_native_mob_rightclick",
			l_register_on_native_mob_rightclick, top);
	registerFunction(
			L, "register_on_native_mob_punch", l_register_on_native_mob_punch, top);
	registerFunction(L, "register_native_mob_spawn", l_register_native_mob_spawn, top);
	registerFunction(
			L, "validate_native_mob_definitions", l_validate_native_mob_definitions, top);
	registerFunction(
			L, "register_native_mob_finalize", l_register_native_mob_finalize, top);
	registerFunction(L, "register_native_mob_recovery_commands",
			l_register_native_mob_recovery_commands, top);
	registerFunction(L, "add_native_mob", l_add_native_mob, top);
	registerFunction(L, "get_native_mob_info", l_get_native_mob_info, top);
	registerFunction(L, "get_native_mob_infos_near", l_get_native_mob_infos_near, top);
	registerFunction(L, "get_native_mob_identity", l_get_native_mob_identity, top);
	registerFunction(L, "native_mob_forage", l_native_mob_forage, top);
	registerFunction(L, "register_native_mob_items", l_register_native_mob_items, top);
	registerFunction(L, "get_native_mobs_for_tracks", l_get_native_mobs_for_tracks, top);
	registerFunction(L, "native_mob_track_context", l_native_mob_track_context, top);
	registerFunction(
			L, "initialize_native_mob_tracks", l_initialize_native_mob_tracks, top);
	registerFunction(
			L, "register_native_mob_track_step", l_register_native_mob_track_step, top);
	registerFunction(
			L, "get_native_mob_identities_near", l_get_native_mob_identities_near, top);
	registerFunction(L, "get_native_mob_summary", l_get_native_mob_summary, top);
	registerFunction(L, "get_native_mob_scalar", l_get_native_mob_scalar, top);
	registerFunction(
			L, "has_native_mob_species_near", l_has_native_mob_species_near, top);
	registerFunction(
			L, "count_native_mob_species_near", l_count_native_mob_species_near, top);
	registerFunction(L, "find_native_mob_by_guid", l_find_native_mob_by_guid, top);
	registerFunction(L, "find_native_mob_by_legacy_source_guid",
			l_find_native_mob_by_legacy_source_guid, top);
	registerFunction(
			L, "native_mob_remembers_player", l_native_mob_remembers_player, top);
	registerFunction(L, "set_native_mob_stat", l_set_native_mob_stat, top);
	registerFunction(L, "set_native_mob_task_target", l_set_native_mob_task_target, top);
	registerFunction(L, "set_native_mob_sleep_pose", l_set_native_mob_sleep_pose, top);
	registerFunction(L, "get_native_mob_task_status", l_get_native_mob_task_status, top);
	registerFunction(L, "native_mob_select_job", l_native_mob_select_job, top);
	registerFunction(L, "native_mob_plan_claim", l_native_mob_plan_claim, top);
	registerFunction(L, "native_mob_rank_claim", l_native_mob_rank_claim, top);
	registerFunction(L, "native_mob_villager_select_claim",
			l_native_mob_villager_select_claim, top);
	registerFunction(L, "native_mob_villager_collect_claim_candidates",
			l_native_mob_villager_collect_claim_candidates, top);
	registerFunction(L, "native_mob_villager_claim", l_native_mob_villager_claim, top);
	registerFunction(
			L, "native_mob_sync_claim_leases", l_native_mob_sync_claim_leases, top);
	registerFunction(L, "native_mob_acquire_lease", l_native_mob_acquire_lease, top);
	registerFunction(L, "native_mob_release_lease", l_native_mob_release_lease, top);
	registerFunction(L, "native_mob_renew_lease", l_native_mob_renew_lease, top);
	registerFunction(L, "native_mob_execution_step", l_native_mob_execution_step, top);
	registerFunction(
			L, "native_village_brain_context", l_native_village_brain_context, top);
	registerFunction(L, "native_village_brain_configured_context",
			l_native_village_brain_configured_context, top);
	registerFunction(L, "native_village_brain_context_mode",
			l_native_village_brain_context_mode, top);
	registerFunction(L, "native_village_brain_job_category",
			l_native_village_brain_job_category, top);
	registerFunction(
			L, "native_village_brain_mandatory", l_native_village_brain_mandatory, top);
	registerFunction(
			L, "native_village_brain_work_open", l_native_village_brain_work_open, top);
	registerFunction(L, "native_village_brain_meal_windows",
			l_native_village_brain_meal_windows, top);
	registerFunction(L, "native_village_brain_earth_mob_schedule",
			l_native_village_brain_earth_mob_schedule, top);
	registerFunction(
			L, "native_village_brain_calendar", l_native_village_brain_calendar, top);
	registerFunction(L, "native_village_brain_visit_window",
			l_native_village_brain_visit_window, top);
	registerFunction(
			L, "native_village_brain_work_start", l_native_village_brain_work_start, top);
	registerFunction(
			L, "native_village_brain_venue_open", l_native_village_brain_venue_open, top);
	registerFunction(
			L, "native_village_brain_meal_needs", l_native_village_brain_meal_needs, top);
	registerFunction(
			L, "native_village_brain_decide", l_native_village_brain_decide, top);
	registerFunction(L, "native_village_brain_meal_choice",
			l_native_village_brain_meal_choice, top);
	registerFunction(L, "native_village_brain_set_meal_choice",
			l_native_village_brain_set_meal_choice, top);
	registerFunction(L, "native_village_brain_social_choice",
			l_native_village_brain_social_choice, top);
	registerFunction(L, "native_village_brain_set_social_choice",
			l_native_village_brain_set_social_choice, top);
	registerFunction(L, "native_mob_travel_sweep", l_native_mob_travel_sweep, top);
	registerFunction(L, "native_mob_register_travel_sweep",
			l_native_mob_register_travel_sweep, top);
	registerFunction(L, "native_mob_villager_travel_context",
			l_native_mob_villager_travel_context, top);
	registerFunction(L, "native_mob_villager_travel_start",
			l_native_mob_villager_travel_start, top);
	registerFunction(L, "native_mob_villager_travel_prepare",
			l_native_mob_villager_travel_prepare, top);
	registerFunction(L, "native_mob_villager_travel_route",
			l_native_mob_villager_travel_route, top);
	registerFunction(L, "native_mob_villager_refresh_seed_approach",
			l_native_mob_villager_refresh_seed_approach, top);
	registerFunction(L, "native_mob_villager_prepare_claimed_job",
			l_native_mob_villager_prepare_claimed_job, top);
	registerFunction(L, "native_mob_villager_travel_launch",
			l_native_mob_villager_travel_launch, top);
	registerFunction(L, "native_mob_villager_start_travel",
			l_native_mob_villager_start_travel, top);
	registerFunction(L, "native_mob_refresh_recovered_route",
			l_native_mob_refresh_recovered_route, top);
	registerFunction(
			L, "native_mob_execution_retarget", l_native_mob_execution_retarget, top);
	registerFunction(
			L, "native_mob_execution_finish", l_native_mob_execution_finish, top);
	registerFunction(
			L, "native_mob_execution_forget", l_native_mob_execution_forget, top);
	registerFunction(L, "native_mob_inherited_job_priorities",
			l_native_mob_inherited_job_priorities, top);
	registerFunction(L, "native_mob_job_occupancy", l_native_mob_job_occupancy, top);
	registerFunction(L, "native_mob_job_claim_state", l_native_mob_job_claim_state, top);
	registerFunction(
			L, "native_mob_villager_job_states", l_native_mob_villager_job_states, top);
	registerFunction(L, "native_mob_villager_should_preempt",
			l_native_mob_villager_should_preempt, top);
	registerFunction(L, "native_mob_villager_claim_commit",
			l_native_mob_villager_claim_commit, top);
	registerFunction(L, "native_mob_villager_prepare_claim",
			l_native_mob_villager_prepare_claim, top);
	registerFunction(L, "native_mob_villager_claim_context",
			l_native_mob_villager_claim_context, top);
	registerFunction(
			L, "native_mob_job_claim_candidates", l_native_mob_job_claim_candidates, top);
	registerFunction(
			L, "native_mob_delivery_handoffs", l_native_mob_delivery_handoffs, top);
	registerFunction(L, "native_mob_worker_dig_tool", l_native_mob_worker_dig_tool, top);
	registerFunction(
			L, "native_mob_stockpile_dig_tool", l_native_mob_stockpile_dig_tool, top);
	registerFunction(L, "native_mob_stable_mining_support",
			l_native_mob_stable_mining_support, top);
	registerFunction(
			L, "native_mob_job_dependency_state", l_native_mob_job_dependency_state, top);
	registerFunction(L, "native_mob_job_dependencies_satisfied",
			l_native_mob_job_dependencies_satisfied, top);
	registerFunction(L, "native_mob_job_dependency_retry_ready",
			l_native_mob_job_dependency_retry_ready, top);
	registerFunction(L, "native_mob_defer_failed_prerequisite",
			l_native_mob_defer_failed_prerequisite, top);
	registerFunction(L, "native_mob_resolve_completed_prerequisite",
			l_native_mob_resolve_completed_prerequisite, top);
	registerFunction(L, "native_mob_repair_job_dependencies",
			l_native_mob_repair_job_dependencies, top);
	registerFunction(L, "native_mob_register_job_dependencies_api",
			l_native_mob_register_job_dependencies_api, top);
	registerFunction(L, "native_mob_register_dropped_item_recovery_api",
			l_native_mob_register_dropped_item_recovery_api, top);
	registerFunction(L, "native_mob_job_dependency_link_allowed",
			l_native_mob_job_dependency_link_allowed, top);
	registerFunction(
			L, "native_mob_worker_job_state", l_native_mob_worker_job_state, top);
	registerFunction(L, "native_mob_worker_has_usable_cargo_job",
			l_native_mob_worker_has_usable_cargo_job, top);
	registerFunction(L, "native_mob_worker_has_needed_build_material",
			l_native_mob_worker_has_needed_build_material, top);
	registerFunction(L, "native_mob_gather_recovery_eligible",
			l_native_mob_gather_recovery_eligible, top);
	registerFunction(L, "native_mob_job_index", l_native_mob_job_index, top);
	registerFunction(
			L, "native_mob_project_job_indices", l_native_mob_project_job_indices, top);
	registerFunction(L, "native_mob_stuck_cut_mining_area",
			l_native_mob_stuck_cut_mining_area, top);
	registerFunction(L, "native_mob_job_cargo_state", l_native_mob_job_cargo_state, top);
	registerFunction(L, "native_mob_resident_inventory_counts",
			l_native_mob_resident_inventory_counts, top);
	registerFunction(L, "native_mob_resident_inventory_can_store",
			l_native_mob_resident_inventory_can_store, top);
	registerFunction(L, "native_mob_resident_inventory_take_plan",
			l_native_mob_resident_inventory_take_plan, top);
	registerFunction(L, "native_mob_resident_inventory_stow_plan",
			l_native_mob_resident_inventory_stow_plan, top);
	registerFunction(L, "native_mob_tool_inventory_summary",
			l_native_mob_tool_inventory_summary, top);
	registerFunction(
			L, "native_mob_tool_dig_profiles", l_native_mob_tool_dig_profiles, top);
	registerFunction(L, "native_mob_sword_rank", l_native_mob_sword_rank, top);
	registerFunction(L, "native_mob_register_tool_recipe_api",
			l_native_mob_register_tool_recipe_api, top);
	registerFunction(L, "native_mob_normalize_processing_inputs",
			l_native_mob_normalize_processing_inputs, top);
	registerFunction(L, "native_mob_find_processing_recipe",
			l_native_mob_find_processing_recipe, top);
	registerFunction(
			L, "native_mob_queue_processing", l_native_mob_queue_processing, top);
	registerFunction(L, "native_mob_plan_processing_slots",
			l_native_mob_plan_processing_slots, top);
	registerFunction(L, "native_mob_processing_journal_state",
			l_native_mob_processing_journal_state, top);
	registerFunction(L, "native_mob_processing_conflicts_with_build",
			l_native_mob_processing_conflicts_with_build, top);
	registerFunction(L, "native_mob_plan_build_processing_dependency",
			l_native_mob_plan_build_processing_dependency, top);
	registerFunction(L, "native_mob_reconcile_processing_prepare",
			l_native_mob_reconcile_processing_prepare, top);
	registerFunction(L, "native_mob_recover_committed_processing",
			l_native_mob_recover_committed_processing, top);
	registerFunction(L, "native_mob_commit_processing_inventory",
			l_native_mob_commit_processing_inventory, top);
	registerFunction(L, "native_mob_processed_processing_status",
			l_native_mob_processed_processing_status, top);
	registerFunction(L, "native_mob_register_processing_api",
			l_native_mob_register_processing_api, top);
	registerFunction(L, "native_mob_furnace_inventory_state",
			l_native_mob_furnace_inventory_state, top);
	registerFunction(L, "native_mob_furnace_state_matches",
			l_native_mob_furnace_state_matches, top);
	registerFunction(L, "native_mob_furnace_outputs_empty",
			l_native_mob_furnace_outputs_empty, top);
	registerFunction(L, "native_mob_furnace_single_output",
			l_native_mob_furnace_single_output, top);
	registerFunction(L, "native_mob_validate_cooking_recipe",
			l_native_mob_validate_cooking_recipe, top);
	registerFunction(L, "native_mob_furnace_commit_cooked_product",
			l_native_mob_furnace_commit_cooked_product, top);
	registerFunction(L, "native_mob_furnace_transfer_to_resident",
			l_native_mob_furnace_transfer_to_resident, top);
	registerFunction(L, "native_mob_cooking_job_completed",
			l_native_mob_cooking_job_completed, top);
	registerFunction(L, "native_mob_pick_cooking_stock_item",
			l_native_mob_pick_cooking_stock_item, top);
	registerFunction(L, "native_mob_register_cooking_return_fuel_handler",
			l_native_mob_register_cooking_return_fuel_handler, top);
	registerFunction(L, "native_mob_refresh_cook_standing",
			l_native_mob_refresh_cook_standing, top);
	registerFunction(L, "native_mob_register_soil_retarget",
			l_native_mob_register_soil_retarget, top);
	registerFunction(L, "native_mob_register_quarry_overburden_validation",
			l_native_mob_register_quarry_overburden_validation, top);
	registerFunction(L, "native_mob_register_wheat_retarget",
			l_native_mob_register_wheat_retarget, top);
	registerFunction(L, "native_mob_register_wheat_harvest_queue",
			l_native_mob_register_wheat_harvest_queue, top);
	registerFunction(L, "native_mob_register_crop_harvest_queue",
			l_native_mob_register_crop_harvest_queue, top);
	registerFunction(L, "native_mob_register_crop_till_queue",
			l_native_mob_register_crop_till_queue, top);
	registerFunction(
			L, "native_mob_register_tree_queue", l_native_mob_register_tree_queue, top);
	registerFunction(L, "native_mob_register_managed_successors",
			l_native_mob_register_managed_successors, top);
	registerFunction(
			L, "native_mob_move_cooking_job", l_native_mob_move_cooking_job, top);
	registerFunction(L, "native_mob_register_cooking_job_handler",
			l_native_mob_register_cooking_job_handler, top);
	registerFunction(L, "native_mob_queue_default_cooking_recipe",
			l_native_mob_queue_default_cooking_recipe, top);
	registerFunction(
			L, "native_mob_register_furnace_api", l_native_mob_register_furnace_api, top);
	registerFunction(
			L, "native_mob_furnace_prepare_load", l_native_mob_furnace_prepare_load, top);
	registerFunction(
			L, "native_mob_furnace_finish_load", l_native_mob_furnace_finish_load, top);
	registerFunction(L, "native_mob_furnace_recover_pending",
			l_native_mob_furnace_recover_pending, top);
	registerFunction(L, "native_mob_processing_target_context",
			l_native_mob_processing_target_context, top);
	registerFunction(L, "native_mob_processing_add_target",
			l_native_mob_processing_add_target, top);
	registerFunction(L, "native_mob_processing_add_village_targets",
			l_native_mob_processing_add_village_targets, top);
	registerFunction(L, "native_mob_processing_stock_counts",
			l_native_mob_processing_stock_counts, top);
	registerFunction(
			L, "native_mob_processing_has_hoe", l_native_mob_processing_has_hoe, top);
	registerFunction(L, "native_mob_processing_store_targets",
			l_native_mob_processing_store_targets, top);
	registerFunction(
			L, "native_mob_builder_has_material", l_native_mob_builder_has_material, top);
	registerFunction(L, "native_mob_link_material_producers",
			l_native_mob_link_material_producers, top);
	registerFunction(L, "native_mob_is_farming_hoe", l_native_mob_is_farming_hoe, top);
	registerFunction(
			L, "native_mob_best_stockpile_hoe", l_native_mob_best_stockpile_hoe, top);
	registerFunction(
			L, "native_mob_best_stockpile_sword", l_native_mob_best_stockpile_sword, top);
	registerFunction(
			L, "native_mob_best_stockpile_axe", l_native_mob_best_stockpile_axe, top);
	registerFunction(L, "native_mob_lumber_stockpile_counts",
			l_native_mob_lumber_stockpile_counts, top);
	registerFunction(
			L, "native_mob_lumber_bootstrap", l_native_mob_lumber_bootstrap, top);
	registerFunction(L, "native_mob_lumber_continue", l_native_mob_lumber_continue, top);
	registerFunction(
			L, "native_mob_lumber_stock_targets", l_native_mob_lumber_stock_targets, top);
	registerFunction(
			L, "native_mob_lumber_worker_scan", l_native_mob_lumber_worker_scan, top);
	registerFunction(
			L, "native_mob_lumber_job_selection", l_native_mob_lumber_job_selection, top);
	registerFunction(L, "native_mob_lumber_demand_context",
			l_native_mob_lumber_demand_context, top);
	registerFunction(L, "native_mob_lumber_auto_candidate",
			l_native_mob_lumber_auto_candidate, top);
	registerFunction(L, "native_mob_lumber_accept_candidate",
			l_native_mob_lumber_accept_candidate, top);
	registerFunction(
			L, "native_mob_lumber_queue_match", l_native_mob_lumber_queue_match, top);
	registerFunction(
			L, "native_mob_lumber_area_survey", l_native_mob_lumber_area_survey, top);
	registerFunction(L, "native_mob_lumber_tool_chain_step",
			l_native_mob_lumber_tool_chain_step, top);
	registerFunction(
			L, "native_mob_connect_lumber_chain", l_native_mob_connect_lumber_chain, top);
	registerFunction(
			L, "native_mob_next_hoe_upgrade", l_native_mob_next_hoe_upgrade, top);
	registerFunction(
			L, "native_mob_next_sword_upgrade", l_native_mob_next_sword_upgrade, top);
	registerFunction(
			L, "native_mob_plan_guard_weapon", l_native_mob_plan_guard_weapon, top);
	registerFunction(L, "native_mob_quarry_cargo_decision",
			l_native_mob_quarry_cargo_decision, top);
	registerFunction(L, "native_mob_in_quarry", l_native_mob_in_quarry, top);
	registerFunction(
			L, "native_mob_preempt_candidates", l_native_mob_preempt_candidates, top);
	registerFunction(L, "native_mob_preempt_job_candidates",
			l_native_mob_preempt_job_candidates, top);
	registerFunction(
			L, "native_mob_schedule_workers", l_native_mob_schedule_workers, top);
	registerFunction(L, "native_mob_worker_scheduler_context",
			l_native_mob_worker_scheduler_context, top);
	registerFunction(
			L, "native_mob_worker_scheduler_add", l_native_mob_worker_scheduler_add, top);
	registerFunction(L, "native_mob_worker_scheduler_remove",
			l_native_mob_worker_scheduler_remove, top);
	registerFunction(L, "native_mob_worker_scheduler_step",
			l_native_mob_worker_scheduler_step, top);
	registerFunction(L, "native_mob_worker_gallery_retreat_step",
			l_native_mob_worker_gallery_retreat_step, top);
	registerFunction(L, "native_mob_worker_eligibility_gate",
			l_native_mob_worker_eligibility_gate, top);
	registerFunction(L, "native_mob_worker_quarry_cargo_return_needed",
			l_native_mob_worker_quarry_cargo_return_needed, top);
	registerFunction(
			L, "native_mob_worker_carried_cargo", l_native_mob_worker_carried_cargo, top);
	registerFunction(L, "native_mob_worker_inventory_delivery",
			l_native_mob_worker_inventory_delivery, top);
	registerFunction(
			L, "native_mob_worker_village_brain", l_native_mob_worker_village_brain, top);
	registerFunction(L, "native_mob_worker_quarry_escape_clearance",
			l_native_mob_worker_quarry_escape_clearance, top);
	registerFunction(
			L, "native_mob_worker_start_failure", l_native_mob_worker_start_failure, top);
	registerFunction(
			L, "native_mob_worker_recovery_step", l_native_mob_worker_recovery_step, top);
	registerFunction(L, "native_mob_worker_job_state_cached",
			l_native_mob_worker_job_state_cached, top);
	registerFunction(L, "native_mob_worker_preemption_check",
			l_native_mob_worker_preemption_check, top);
	registerFunction(
			L, "native_mob_worker_travel_poll", l_native_mob_worker_travel_poll, top);
	registerFunction(
			L, "native_mob_worker_start_travel", l_native_mob_worker_start_travel, top);
	registerFunction(L, "native_mob_worker_prepare_job_start",
			l_native_mob_worker_prepare_job_start, top);
	registerFunction(
			L, "native_mob_worker_arrival_step", l_native_mob_worker_arrival_step, top);
	registerFunction(L, "native_mob_worker_eligibility_callback",
			l_native_mob_worker_eligibility_callback, top);
	registerFunction(L, "native_mob_worker_job_state_callback",
			l_native_mob_worker_job_state_callback, top);
	registerFunction(
			L, "native_mob_worker_cargo_guard", l_native_mob_worker_cargo_guard, top);
	registerFunction(L, "native_mob_worker_preemption_step",
			l_native_mob_worker_preemption_step, top);
	registerFunction(
			L, "native_mob_worker_idle_start", l_native_mob_worker_idle_start, top);
	registerFunction(
			L, "native_mob_worker_movement_step", l_native_mob_worker_movement_step, top);
	registerFunction(
			L, "native_mob_worker_runtime_step", l_native_mob_worker_runtime_step, top);
	registerFunction(
			L, "native_mob_worker_preflight", l_native_mob_worker_preflight, top);
	registerFunction(
			L, "native_mob_worker_interrupt", l_native_mob_worker_interrupt, top);
	registerFunction(
			L, "native_mob_guard_patrol_points", l_native_mob_guard_patrol_points, top);
	registerFunction(
			L, "native_mob_guard_patrol_select", l_native_mob_guard_patrol_select, top);
	registerFunction(
			L, "native_mob_guard_patrol_step", l_native_mob_guard_patrol_step, top);
	registerFunction(
			L, "native_mob_is_defense_threat", l_native_mob_is_defense_threat, top);
	registerFunction(L, "native_mob_defense_scan_candidates",
			l_native_mob_defense_scan_candidates, top);
	registerFunction(L, "native_mob_report_village_threat",
			l_native_mob_report_village_threat, top);
	registerFunction(
			L, "native_mob_raise_village_alarm", l_native_mob_raise_village_alarm, top);
	registerFunction(L, "native_mob_defense_prune_sightings",
			l_native_mob_defense_prune_sightings, top);
	registerFunction(
			L, "native_mob_configure_defense", l_native_mob_configure_defense, top);
	registerFunction(
			L, "native_mob_guard_target_select", l_native_mob_guard_target_select, top);
	registerFunction(L, "native_mob_guard_intercept_target",
			l_native_mob_guard_intercept_target, top);
	registerFunction(L, "native_mob_guard_attack", l_native_mob_guard_attack, top);
	registerFunction(
			L, "native_mob_villager_punch_alarm", l_native_mob_villager_punch_alarm, top);
	registerFunction(L, "native_mob_first_reachable", l_native_mob_first_reachable, top);
	registerFunction(
			L, "native_mob_find_village_shelter", l_native_mob_find_village_shelter, top);
	registerFunction(L, "native_mob_active_shelter", l_native_mob_active_shelter, top);
	registerFunction(L, "native_mob_defense_step", l_native_mob_defense_step, top);
	registerFunction(L, "native_mob_worker_preempt_cleanup",
			l_native_mob_worker_preempt_cleanup, top);
	registerFunction(L, "native_mob_worker_stuck_clearance",
			l_native_mob_worker_stuck_clearance, top);
	registerFunction(L, "native_mob_worker_quarry_blocked_route",
			l_native_mob_worker_quarry_blocked_route, top);
	registerFunction(
			L, "native_mob_worker_travel_retry", l_native_mob_worker_travel_retry, top);
	registerFunction(L, "native_mob_worker_arrival_preempt",
			l_native_mob_worker_arrival_preempt, top);
	registerFunction(L, "native_mob_worker_validate_target",
			l_native_mob_worker_validate_target, top);
	registerFunction(L, "native_mob_worker_execute_handler",
			l_native_mob_worker_execute_handler, top);
	registerFunction(L, "native_mob_worker_finish_arrived",
			l_native_mob_worker_finish_arrived, top);
	registerFunction(L, "native_mob_worker_refresh_blocked_approach",
			l_native_mob_worker_refresh_blocked_approach, top);
	registerFunction(
			L, "native_mob_worker_fail_travel", l_native_mob_worker_fail_travel, top);
	registerFunction(L, "native_mob_worker_recovery_retry",
			l_native_mob_worker_recovery_retry, top);
	registerFunction(L, "native_mob_worker_recovery_reason",
			l_native_mob_worker_recovery_reason, top);
	registerFunction(L, "native_mob_worker_quarry_route_unavailable",
			l_native_mob_worker_quarry_route_unavailable, top);
	registerFunction(
			L, "native_mob_build_cell_matches", l_native_mob_build_cell_matches, top);
	registerFunction(
			L, "native_mob_missing_build_step", l_native_mob_missing_build_step, top);
	registerFunction(L, "native_mob_build_template_summary",
			l_native_mob_build_template_summary, top);
	registerFunction(L, "native_mob_rotate_build_position",
			l_native_mob_rotate_build_position, top);
	registerFunction(
			L, "native_mob_oriented_build_step", l_native_mob_oriented_build_step, top);
	registerFunction(
			L, "native_mob_build_template_cells", l_native_mob_build_template_cells, top);
	registerFunction(
			L, "native_mob_stable_build_support", l_native_mob_stable_build_support, top);
	registerFunction(
			L, "native_mob_safe_node_position", l_native_mob_safe_node_position, top);
	registerFunction(
			L, "native_mob_safe_road_surface", l_native_mob_safe_road_surface, top);
	registerFunction(L, "native_mob_object_intersects_box",
			l_native_mob_object_intersects_box, top);
	registerFunction(L, "native_mob_body_intersects_nodes",
			l_native_mob_body_intersects_nodes, top);
	registerFunction(L, "native_mob_resident_recovery_state",
			l_native_mob_resident_recovery_state, top);
	registerFunction(L, "native_mob_resident_recovery_context",
			l_native_mob_resident_recovery_context, top);
	registerFunction(L, "native_mob_resident_recovery_candidate",
			l_native_mob_resident_recovery_candidate, top);
	registerFunction(L, "native_mob_resident_recovery_observe",
			l_native_mob_resident_recovery_observe, top);
	registerFunction(L, "native_mob_resident_recovery_drop_state",
			l_native_mob_resident_recovery_drop_state, top);
	registerFunction(L, "native_mob_resident_recovery_quarry_route_state",
			l_native_mob_resident_recovery_quarry_route_state, top);
	registerFunction(L, "native_mob_resident_recovery_quarry_tread_state",
			l_native_mob_resident_recovery_quarry_tread_state, top);
	registerFunction(L, "native_mob_resident_recovery_quarry_escape",
			l_native_mob_resident_recovery_quarry_escape, top);
	registerFunction(L, "native_mob_resident_recovery_path_clearance",
			l_native_mob_resident_recovery_path_clearance, top);
	registerFunction(L, "native_mob_resident_recovery_stuck_gate",
			l_native_mob_resident_recovery_stuck_gate, top);
	registerFunction(L, "native_mob_resident_recovery_step",
			l_native_mob_resident_recovery_step, top);
	registerFunction(L, "native_mob_resident_recovery_find_landing",
			l_native_mob_resident_recovery_find_landing, top);
	registerFunction(L, "native_mob_resident_recovery_apply",
			l_native_mob_resident_recovery_apply, top);
	registerFunction(L, "native_mob_resident_one_node_hole",
			l_native_mob_resident_one_node_hole, top);
	registerFunction(L, "native_mob_bed_standing", l_native_mob_bed_standing, top);
	registerFunction(L, "native_mob_validate_build_template",
			l_native_mob_validate_build_template, top);
	registerFunction(L, "native_village_filter_standing_candidates",
			l_native_village_filter_standing_candidates, top);
	registerFunction(L, "native_village_area_for", l_native_village_area_for, top);
	registerFunction(
			L, "native_village_in_approved_area", l_native_village_in_approved_area, top);
	registerFunction(L, "native_village_inside", l_native_village_inside, top);
	registerFunction(L, "native_village_near", l_native_village_near, top);
	registerFunction(L, "native_village_line_to_node_clear",
			l_native_village_line_to_node_clear, top);
	registerFunction(L, "native_village_standing_candidates",
			l_native_village_standing_candidates, top);
	registerFunction(L, "native_village_reachable_candidate",
			l_native_village_reachable_candidate, top);
	registerFunction(L, "native_village_find_reachable_standing",
			l_native_village_find_reachable_standing, top);
	registerFunction(
			L, "native_village_find_worksite", l_native_village_find_worksite, top);
	registerFunction(L, "native_mob_shallow_standing_water",
			l_native_mob_shallow_standing_water, top);
	registerFunction(L, "native_village_install_bed", l_native_village_install_bed, top);
	registerFunction(L, "native_village_validate_template_step",
			l_native_village_validate_template_step, top);
	registerFunction(L, "native_village_inspect_bed", l_native_village_inspect_bed, top);
	registerFunction(L, "native_village_place_node", l_native_village_place_node, top);
	registerFunction(L, "native_guest_bed_checked_standing",
			l_native_guest_bed_checked_standing, top);
	registerFunction(L, "native_guest_bed_game_time", l_native_guest_bed_game_time, top);
	registerFunction(
			L, "native_guest_bed_remove_expired", l_native_guest_bed_remove_expired, top);
	registerFunction(
			L, "native_guest_bed_service_check", l_native_guest_bed_service_check, top);
	registerFunction(
			L, "native_guest_bed_create_booking", l_native_guest_bed_create_booking, top);
	registerFunction(
			L, "native_guest_bed_renew_booking", l_native_guest_bed_renew_booking, top);
	registerFunction(L, "native_guest_bed_validate_index_entry",
			l_native_guest_bed_validate_index_entry, top);
	registerFunction(L, "native_guest_bed_position_from_node",
			l_native_guest_bed_position_from_node, top);
	registerFunction(
			L, "native_guest_bed_index_decode", l_native_guest_bed_index_decode, top);
	registerFunction(
			L, "native_guest_bed_index_clear", l_native_guest_bed_index_clear, top);
	registerFunction(
			L, "native_guest_bed_reservation_at", l_native_guest_bed_reservation_at, top);
	registerFunction(
			L, "native_guest_bed_register_api", l_native_guest_bed_register_api, top);
	registerFunction(L, "native_village_register_entity_callbacks",
			l_native_village_register_entity_callbacks, top);
	registerFunction(L, "native_village_register_rules_api",
			l_native_village_register_rules_api, top);
	registerFunction(L, "native_village_flush_resident_death_drops",
			l_native_village_flush_resident_death_drops, top);
	registerFunction(L, "native_village_resident_inventory_stow",
			l_native_village_resident_inventory_stow, top);
	registerFunction(L, "native_village_resident_inventory_take",
			l_native_village_resident_inventory_take, top);
	registerFunction(L, "native_village_resident_inventory_stage",
			l_native_village_resident_inventory_stage, top);
	registerFunction(L, "native_village_resident_inventory_pending_count",
			l_native_village_resident_inventory_pending_count, top);
	registerFunction(L, "native_village_resident_inventory_query",
			l_native_village_resident_inventory_query, top);
	registerFunction(L, "native_village_register_resident_inventory_api",
			l_native_village_register_resident_inventory_api, top);
	registerFunction(L, "native_village_register_resident_transfer_queues",
			l_native_village_register_resident_transfer_queues, top);
	registerFunction(L, "native_village_register_gallery_shift_api",
			l_native_village_register_gallery_shift_api, top);
	registerFunction(L, "native_village_register_flexible_sites_api",
			l_native_village_register_flexible_sites_api, top);
	registerFunction(L, "native_village_register_flexible_layout_api",
			l_native_village_register_flexible_layout_api, top);
	registerFunction(L, "native_village_register_wheat_planting_api",
			l_native_village_register_wheat_planting_api, top);
	registerFunction(L, "native_village_register_flexible_identity_api",
			l_native_village_register_flexible_identity_api, top);
	registerFunction(L, "native_village_register_field_expansion_api",
			l_native_village_register_field_expansion_api, top);
	registerFunction(L, "native_village_register_resident_transfer_handlers",
			l_native_village_register_resident_transfer_handlers, top);
	registerFunction(L, "native_village_register_idle_gather_planner_api",
			l_native_village_register_idle_gather_planner_api, top);
	registerFunction(L, "native_village_register_auto_forage_planner_api",
			l_native_village_register_auto_forage_planner_api, top);
	registerFunction(L, "native_village_register_default_tools_api",
			l_native_village_register_default_tools_api, top);
	registerFunction(L, "native_village_register_build_site_api",
			l_native_village_register_build_site_api, top);
	registerFunction(L, "native_village_register_default_placement_api",
			l_native_village_register_default_placement_api, top);
	registerFunction(L, "native_village_register_gallery_support_api",
			l_native_village_register_gallery_support_api, top);
	registerFunction(L, "native_village_register_flexible_build_api",
			l_native_village_register_flexible_build_api, top);
	registerFunction(L, "native_village_register_house_road_links_api",
			l_native_village_register_house_road_links_api, top);
	registerFunction(L, "native_village_register_snow_api",
			l_native_village_register_snow_api, top);
	registerFunction(L, "native_village_register_bootstrap_clear_api",
			l_native_village_register_bootstrap_clear_api, top);
	registerFunction(L, "native_village_register_lighting_api",
			l_native_village_register_lighting_api, top);
	registerFunction(L, "native_village_register_default_wood_processing_api",
			l_native_village_register_default_wood_processing_api, top);
	registerFunction(L, "native_village_register_bootstrap_food_api",
			l_native_village_register_bootstrap_food_api, top);
	registerFunction(L, "native_village_register_resident_transfers_module_api",
			l_native_village_register_resident_transfers_module_api, top);
	registerFunction(L, "native_village_register_room_extension_api",
			l_native_village_register_room_extension_api, top);
	registerFunction(L, "native_village_register_road_repair_api",
			l_native_village_register_road_repair_api, top);
	registerFunction(L, "native_village_register_job_recovery_api",
			l_native_village_register_job_recovery_api, top);
	registerFunction(L, "native_village_register_delivery_api",
			l_native_village_register_delivery_api, top);
	registerFunction(L, "native_village_register_village_store_api",
			l_native_village_register_village_store_api, top);
	registerFunction(L, "native_village_register_stockpile_api",
			l_native_village_register_stockpile_api, top);
	registerFunction(L, "native_village_register_travel_module_api",
			l_native_village_register_travel_module_api, top);
	registerFunction(L, "native_village_register_perimeter_retirement_api",
			l_native_village_register_perimeter_retirement_api, top);
	registerFunction(L, "native_village_register_gather_jobs_api",
			l_native_village_register_gather_jobs_api, top);
	registerFunction(L, "native_village_register_service_paths_api",
			l_native_village_register_service_paths_api, top);
	registerFunction(L, "native_village_register_gallery_stairs_api",
			l_native_village_register_gallery_stairs_api, top);
	registerFunction(L, "native_village_register_bootstrap_paths_api",
			l_native_village_register_bootstrap_paths_api, top);
	registerFunction(L, "native_village_register_harvest_drop_guard",
			l_native_village_register_harvest_drop_guard, top);
	registerFunction(L, "native_mob_register_resident_recovery_api",
			l_native_mob_register_resident_recovery_api, top);
	registerFunction(L, "native_mob_register_job_claim_api",
			l_native_mob_register_job_claim_api, top);
	registerFunction(L, "native_mob_register_retarget_work_api",
			l_native_mob_register_retarget_work_api, top);
	registerFunction(L, "native_mob_spawner_action", l_native_mob_spawner_action, top);
	registerFunction(
			L, "native_mob_register_travel_api", l_native_mob_register_travel_api, top);
	registerFunction(L, "native_mob_worker_runtime_context",
			l_native_mob_worker_runtime_context, top);
	registerFunction(L, "native_village_register_harvest_drop_guard",
			l_native_village_register_harvest_drop_guard, top);
	registerFunction(L, "native_village_worker_job_prerequisites",
			l_native_village_worker_job_prerequisites, top);
	registerFunction(
			L, "native_village_worker_postpone", l_native_village_worker_postpone, top);
	registerFunction(L, "register_native_mob_worker_scheduler",
			l_register_native_mob_worker_scheduler, top);
	registerFunction(
			L, "register_native_periodic_step", l_register_native_periodic_step, top);
	registerFunction(L, "native_mob_spawn_scheduler_context",
			l_native_mob_spawn_scheduler_context, top);
	registerFunction(
			L, "native_mob_spawn_scheduler_due", l_native_mob_spawn_scheduler_due, top);
	registerFunction(L, "native_mob_spawn_scheduler_cycle",
			l_native_mob_spawn_scheduler_cycle, top);
	registerFunction(L, "native_mob_spawn_scheduler_run_attempts",
			l_native_mob_spawn_scheduler_run_attempts, top);
	registerFunction(L, "native_mob_spawn_scheduler_run_native_attempts",
			l_native_mob_spawn_scheduler_run_native_attempts, top);
	registerFunction(L, "native_mob_spawn_scheduler_run_cycle",
			l_native_mob_spawn_scheduler_run_cycle, top);
	registerFunction(
			L, "native_mob_spawn_status_tables", l_native_mob_spawn_status_tables, top);
	registerFunction(
			L, "native_mob_spawn_status_markers", l_native_mob_spawn_status_markers, top);
	registerFunction(
			L, "native_mob_spawn_status_budget", l_native_mob_spawn_status_budget, top);
	registerFunction(L, "native_mob_spawn_runtime", l_native_mob_spawn_runtime, top);
	registerFunction(
			L, "initialize_native_mob_spawn", l_initialize_native_mob_spawn, top);
	registerFunction(L, "native_mob_spawn_scheduler_register",
			l_native_mob_spawn_scheduler_register, top);
	registerFunction(L, "native_mob_spawn_scheduler_finish_cycle",
			l_native_mob_spawn_scheduler_finish_cycle, top);
	registerFunction(L, "native_mob_spawn_scheduler_take_probe",
			l_native_mob_spawn_scheduler_take_probe, top);
	registerFunction(L, "native_mob_spawn_scheduler_status",
			l_native_mob_spawn_scheduler_status, top);
	registerFunction(L, "native_mob_spawn_scheduler_mark_unavailable",
			l_native_mob_spawn_scheduler_mark_unavailable, top);
	registerFunction(L, "native_mob_spawn_scheduler_record_rejection",
			l_native_mob_spawn_scheduler_record_rejection, top);
	registerFunction(L, "native_mob_spawn_scheduler_rejection_snapshot",
			l_native_mob_spawn_scheduler_rejection_snapshot, top);
	registerFunction(
			L, "native_mob_route_cache_context", l_native_mob_route_cache_context, top);
	registerFunction(
			L, "native_mob_route_cache_query", l_native_mob_route_cache_query, top);
	registerFunction(L, "native_mob_route_cache_api", l_native_mob_route_cache_api, top);
	registerFunction(
			L, "native_mob_route_cache_clear", l_native_mob_route_cache_clear, top);
	registerFunction(
			L, "get_native_mob_position_limit", l_get_native_mob_position_limit, top);
	registerFunction(
			L, "native_mob_progression_config", l_native_mob_progression_config, top);
	registerFunction(L, "native_mob_spawn_context", l_native_mob_spawn_context, top);
	registerFunction(L, "native_mob_spawn_context_from_rule_context",
			l_native_mob_spawn_context_from_rule_context, top);
	registerFunction(L, "native_mob_spawn_context_refresh",
			l_native_mob_spawn_context_refresh, top);
	registerFunction(L, "native_mob_spawn_context_dominant_rejection",
			l_native_mob_spawn_context_dominant_rejection, top);
	registerFunction(L, "native_mob_spawn_lua_prey", l_native_mob_spawn_lua_prey, top);
	registerFunction(
			L, "native_mob_spawn_prey_context", l_native_mob_spawn_prey_context, top);
	registerFunction(
			L, "native_mob_spawn_block_context", l_native_mob_spawn_block_context, top);
	registerFunction(L, "native_mob_spawn_block_context_from_rules",
			l_native_mob_spawn_block_context_from_rules, top);
	registerFunction(L, "native_mob_spawn_block_context_refresh",
			l_native_mob_spawn_block_context_refresh, top);
	registerFunction(
			L, "native_mob_spawn_rule_context", l_native_mob_spawn_rule_context, top);
	registerFunction(
			L, "native_mob_species_in_groups", l_native_mob_species_in_groups, top);
	registerFunction(L, "native_mob_spawn_rule_set_enabled",
			l_native_mob_spawn_rule_set_enabled, top);
	registerFunction(L, "native_mob_spawn_rule_is_landmark",
			l_native_mob_spawn_rule_is_landmark, top);
	registerFunction(L, "native_mob_spawn_rule_context_has_rules",
			l_native_mob_spawn_rule_context_has_rules, top);
	registerFunction(
			L, "native_mob_spawn_group_size", l_native_mob_spawn_group_size, top);
	registerFunction(
			L, "native_mob_choose_spawn_rule", l_native_mob_choose_spawn_rule, top);
	registerFunction(
			L, "native_mob_recent_spawn_context", l_native_mob_recent_spawn_context, top);
	registerFunction(L, "native_mob_recent_spawn_remember",
			l_native_mob_recent_spawn_remember, top);
	registerFunction(
			L, "native_mob_recent_spawn_mark", l_native_mob_recent_spawn_mark, top);
	registerFunction(
			L, "native_mob_recent_spawn_prune", l_native_mob_recent_spawn_prune, top);
	registerFunction(L, "native_mob_recent_spawn_contains",
			l_native_mob_recent_spawn_contains, top);
	registerFunction(
			L, "native_mob_recent_spawn_export", l_native_mob_recent_spawn_export, top);
	registerFunction(L, "native_mob_spawn_cooldown_context",
			l_native_mob_spawn_cooldown_context, top);
	registerFunction(L, "native_mob_spawn_cooldown_filter",
			l_native_mob_spawn_cooldown_filter, top);
	registerFunction(
			L, "native_mob_spawn_cooldown_prune", l_native_mob_spawn_cooldown_prune, top);
	registerFunction(
			L, "native_mob_spawn_cooldown_store", l_native_mob_spawn_cooldown_store, top);
	registerFunction(L, "native_mob_spawn_cooldown_remove",
			l_native_mob_spawn_cooldown_remove, top);
	registerFunction(
			L, "native_mob_spawn_cooldown_load", l_native_mob_spawn_cooldown_load, top);
	registerFunction(
			L, "native_mob_spawn_cooldown_save", l_native_mob_spawn_cooldown_save, top);
	registerFunction(L, "native_mob_spawn_cooldown_recover",
			l_native_mob_spawn_cooldown_recover, top);
	registerFunction(L, "native_mob_spawn_cooldown_save_due",
			l_native_mob_spawn_cooldown_save_due, top);
	registerFunction(L, "native_mob_spawn_storage_context",
			l_native_mob_spawn_storage_context, top);
	registerFunction(L, "native_mob_spawn_storage_valid_gametime",
			l_native_mob_spawn_storage_valid_gametime, top);
	registerFunction(
			L, "native_mob_spawn_storage_key", l_native_mob_spawn_storage_key, top);
	registerFunction(L, "native_mob_spawn_storage_ensure_cooldowns",
			l_native_mob_spawn_storage_ensure_cooldowns, top);
	registerFunction(L, "native_mob_spawn_storage_ensure_markers",
			l_native_mob_spawn_storage_ensure_markers, top);
	registerFunction(L, "native_mob_spawn_storage_markers_loaded",
			l_native_mob_spawn_storage_markers_loaded, top);
	registerFunction(L, "native_mob_spawn_storage_get_markers",
			l_native_mob_spawn_storage_get_markers, top);
	registerFunction(L, "native_mob_spawn_storage_get_cooldown_context",
			l_native_mob_spawn_storage_get_cooldown_context, top);
	registerFunction(L, "native_mob_spawn_storage_marker_scan_state",
			l_native_mob_spawn_storage_marker_scan_state, top);
	registerFunction(L, "native_mob_spawn_storage_prune_markers",
			l_native_mob_spawn_storage_prune_markers, top);
	registerFunction(L, "native_mob_spawn_storage_prune_cooldowns",
			l_native_mob_spawn_storage_prune_cooldowns, top);
	registerFunction(L, "native_mob_spawn_storage_resolve_marker",
			l_native_mob_spawn_storage_resolve_marker, top);
	registerFunction(L, "native_mob_spawn_storage_retire_guid",
			l_native_mob_spawn_storage_retire_guid, top);
	registerFunction(L, "native_mob_spawn_storage_begin_marker",
			l_native_mob_spawn_storage_begin_marker, top);
	registerFunction(L, "native_mob_spawn_storage_record_position",
			l_native_mob_spawn_storage_record_position, top);
	registerFunction(L, "native_mob_spawn_storage_record_guid",
			l_native_mob_spawn_storage_record_guid, top);
	registerFunction(L, "native_mob_spawn_storage_forget_position",
			l_native_mob_spawn_storage_forget_position, top);
	registerFunction(L, "native_mob_spawn_storage_finish_marker",
			l_native_mob_spawn_storage_finish_marker, top);
	registerFunction(L, "native_mob_spawn_storage_remove_marker",
			l_native_mob_spawn_storage_remove_marker, top);
	registerFunction(L, "native_mob_spawn_storage_store_cooldown",
			l_native_mob_spawn_storage_store_cooldown, top);
	registerFunction(L, "native_mob_spawn_storage_remove_cooldown",
			l_native_mob_spawn_storage_remove_cooldown, top);
	registerFunction(L, "native_mob_spawn_storage_recover_cooldowns",
			l_native_mob_spawn_storage_recover_cooldowns, top);
	registerFunction(L, "native_mob_spawn_storage_recover_markers",
			l_native_mob_spawn_storage_recover_markers, top);
	registerFunction(
			L, "native_mob_spawn_storage_step", l_native_mob_spawn_storage_step, top);
	registerFunction(L, "native_mob_spawn_storage_save_all",
			l_native_mob_spawn_storage_save_all, top);
	registerFunction(L, "native_mob_spawn_storage_register",
			l_native_mob_spawn_storage_register, top);
	registerFunction(L, "native_mob_spawn_storage_register_retirement",
			l_native_mob_spawn_storage_register_retirement, top);
	registerFunction(L, "native_mob_spawn_storage_enabled",
			l_native_mob_spawn_storage_enabled, top);
	registerFunction(L, "native_mob_spawn_trace", l_native_mob_spawn_trace, top);
	registerFunction(
			L, "native_mob_spawn_trace_attempt", l_native_mob_spawn_trace_attempt, top);
	registerFunction(
			L, "native_mob_spawn_trace_group", l_native_mob_spawn_trace_group, top);
	registerFunction(L, "native_mob_spawn_trace_group_transaction",
			l_native_mob_spawn_trace_group_transaction, top);
	registerFunction(L, "native_earth_mob_population_target",
			l_native_earth_mob_population_target, top);
	registerFunction(L, "native_earth_mob_population_factory",
			l_native_earth_mob_population_factory, top);
	registerFunction(L, "native_mob_bounded_integer_setting",
			l_native_mob_bounded_integer_setting, top);
	registerFunction(
			L, "native_mob_spawn_record_api", l_native_mob_spawn_record_api, top);
	registerFunction(L, "native_earth_mob_population_spawn_step",
			l_native_earth_mob_population_spawn_step, top);
	registerFunction(L, "native_earth_mob_population_spawn_tick",
			l_native_earth_mob_population_spawn_tick, top);
	registerFunction(L, "native_earth_mob_population_spawn_profiles",
			l_native_earth_mob_population_spawn_profiles, top);
	registerFunction(L, "native_earth_mob_population_spawn_register",
			l_native_earth_mob_population_spawn_register, top);
	registerFunction(L, "native_earth_citizen_home_factory",
			l_native_earth_citizen_home_factory, top);
	registerFunction(L, "native_earth_mob_anchor_source_key",
			l_native_earth_mob_anchor_source_key, top);
	registerFunction(L, "native_earth_mob_anchor_source_count",
			l_native_earth_mob_anchor_source_count, top);
	registerFunction(L, "native_earth_mob_anchor_source_count_adjust",
			l_native_earth_mob_anchor_source_count_adjust, top);
	registerFunction(L, "native_earth_mob_route_graph_collect",
			l_native_earth_mob_route_graph_collect, top);
	registerFunction(L, "native_earth_mob_route_graph_compute",
			l_native_earth_mob_route_graph_compute, top);
	registerFunction(L, "native_earth_mob_route_graph_distances",
			l_native_earth_mob_route_graph_distances, top);
	registerFunction(
			L, "native_earth_mob_aquatic_site", l_native_earth_mob_aquatic_site, top);
	registerFunction(
			L, "native_earth_mob_check_site", l_native_earth_mob_check_site, top);
	registerFunction(
			L, "native_earth_mob_local_calendar", l_native_earth_mob_local_calendar, top);
	registerFunction(L, "native_earth_mob_local_calendar_now",
			l_native_earth_mob_local_calendar_now, top);
	registerFunction(
			L, "native_earth_mob_schedule_state", l_native_earth_mob_schedule_state, top);
	registerFunction(L, "native_earth_citizen_work_start_time",
			l_native_earth_citizen_work_start_time, top);
	registerFunction(L, "native_earth_citizen_weekend_visit_open",
			l_native_earth_citizen_weekend_visit_open, top);
	registerFunction(L, "native_earth_citizen_market_visit_open",
			l_native_earth_citizen_market_visit_open, top);
	registerFunction(L, "native_earth_mob_route_component",
			l_native_earth_mob_route_component, top);
	registerFunction(L, "native_earth_mob_route_ids", l_native_earth_mob_route_ids, top);
	registerFunction(
			L, "native_earth_mob_route_contains", l_native_earth_mob_route_contains, top);
	registerFunction(L, "native_earth_mob_route_compatible",
			l_native_earth_mob_route_compatible, top);
	registerFunction(
			L, "native_earth_mob_work_shift", l_native_earth_mob_work_shift, top);
	registerFunction(
			L, "native_earth_mob_workplace_kind", l_native_earth_mob_workplace_kind, top);
	registerFunction(
			L, "native_earth_mob_find_workplace", l_native_earth_mob_find_workplace, top);
	registerFunction(
			L, "native_earth_mob_workplace_leg", l_native_earth_mob_workplace_leg, top);
	registerFunction(
			L, "native_earth_mob_route_target", l_native_earth_mob_route_target, top);
	registerFunction(
			L, "native_earth_mob_venue_filter", l_native_earth_mob_venue_filter, top);
	registerFunction(
			L, "native_earth_mob_venue_reach", l_native_earth_mob_venue_reach, top);
	registerFunction(L, "native_earth_mob_open_workplaces",
			l_native_earth_mob_open_workplaces, top);
	registerFunction(
			L, "native_earth_mob_open_venues", l_native_earth_mob_open_venues, top);
	registerFunction(
			L, "native_earth_mob_nearest_market", l_native_earth_mob_nearest_market, top);
	registerFunction(
			L, "native_earth_mob_market_anchor", l_native_earth_mob_market_anchor, top);
	registerFunction(L, "native_earth_mob_market_seller_eligible",
			l_native_earth_mob_market_seller_eligible, top);
	registerFunction(
			L, "native_earth_mob_market_seller", l_native_earth_mob_market_seller, top);
	registerFunction(L, "native_earth_wildlife_climate_bounds",
			l_native_earth_wildlife_climate_bounds, top);
	registerFunction(L, "native_earth_wildlife_climate_reason",
			l_native_earth_wildlife_climate_reason, top);
	registerFunction(L, "native_earth_wildlife_latitude_reason",
			l_native_earth_wildlife_latitude_reason, top);
	registerFunction(L, "native_earth_wildlife_pasture_candidates",
			l_native_earth_wildlife_pasture_candidates, top);
	registerFunction(L, "native_earth_wildlife_pasture_floor",
			l_native_earth_wildlife_pasture_floor, top);
	registerFunction(L, "native_earth_wildlife_cliff_habitat",
			l_native_earth_wildlife_cliff_habitat, top);
	registerFunction(L, "native_earth_wildlife_marker_ready",
			l_native_earth_wildlife_marker_ready, top);
	registerFunction(L, "native_earth_wildlife_anchor_candidates",
			l_native_earth_wildlife_anchor_candidates, top);
	registerFunction(L, "native_earth_wildlife_unmapped_pasture",
			l_native_earth_wildlife_unmapped_pasture, top);
	registerFunction(L, "native_earth_wildlife_shore_habitat",
			l_native_earth_wildlife_shore_habitat, top);
	registerFunction(L, "native_earth_wildlife_spawn_candidates",
			l_native_earth_wildlife_spawn_candidates, top);
	registerFunction(L, "native_earth_wildlife_filter_candidates",
			l_native_earth_wildlife_filter_candidates, top);
	registerFunction(L, "native_earth_wildlife_aquatic_habitat",
			l_native_earth_wildlife_aquatic_habitat, top);
	registerFunction(L, "native_earth_wildlife_prepare_spawn",
			l_native_earth_wildlife_prepare_spawn, top);
	registerFunction(
			L, "native_earth_wildlife_spawn", l_native_earth_wildlife_spawn, top);
	registerFunction(L, "native_earth_wildlife_write_active",
			l_native_earth_wildlife_write_active, top);
	registerFunction(
			L, "native_earth_wildlife_finalize", l_native_earth_wildlife_finalize, top);
	registerFunction(
			L, "native_earth_mob_find_at_home", l_native_earth_mob_find_at_home, top);
	registerFunction(L, "native_earth_wildlife_register_deactivation",
			l_native_earth_wildlife_register_deactivation, top);
	registerFunction(L, "native_earth_citizen_persist_identity",
			l_native_earth_citizen_persist_identity, top);
	registerFunction(L, "native_earth_citizen_spawn_marker_ready",
			l_native_earth_citizen_spawn_marker_ready, top);
	registerFunction(L, "native_earth_citizen_spawn_pedestrian",
			l_native_earth_citizen_spawn_pedestrian, top);
	registerFunction(
			L, "native_earth_citizen_insert", l_native_earth_citizen_insert, top);
	registerFunction(L, "native_earth_citizen_reconcile_route_actor",
			l_native_earth_citizen_reconcile_route_actor, top);
	registerFunction(L, "native_earth_citizen_attach_route_actor",
			l_native_earth_citizen_attach_route_actor, top);
	registerFunction(L, "native_earth_citizen_population_count",
			l_native_earth_citizen_population_count, top);
	registerFunction(L, "native_earth_citizen_reconcile_identity",
			l_native_earth_citizen_reconcile_identity, top);
	registerFunction(L, "native_earth_citizen_route_identity_stale",
			l_native_earth_citizen_route_identity_stale, top);
	registerFunction(L, "native_earth_citizen_rollback_spawn",
			l_native_earth_citizen_rollback_spawn, top);
	registerFunction(L, "native_earth_citizen_rollback_context",
			l_native_earth_citizen_rollback_context, top);
	registerFunction(L, "native_earth_citizen_queue_rollback",
			l_native_earth_citizen_queue_rollback, top);
	registerFunction(L, "native_earth_citizen_retry_rollbacks",
			l_native_earth_citizen_retry_rollbacks, top);
	registerFunction(L, "native_earth_citizen_queue_death",
			l_native_earth_citizen_queue_death, top);
	registerFunction(L, "native_earth_citizen_retry_deaths",
			l_native_earth_citizen_retry_deaths, top);
	registerFunction(
			L, "native_earth_citizen_on_death", l_native_earth_citizen_on_death, top);
	registerFunction(L, "native_earth_citizen_settle_meal",
			l_native_earth_citizen_settle_meal, top);
	registerFunction(L, "native_earth_citizen_resume_meal",
			l_native_earth_citizen_resume_meal, top);
	registerFunction(L, "native_earth_citizen_feed_ambient_meal",
			l_native_earth_citizen_feed_ambient_meal, top);
	registerFunction(L, "native_earth_citizen_feed_ambient_meal_factory",
			l_native_earth_citizen_feed_ambient_meal_factory, top);
	registerFunction(L, "native_earth_citizen_should_eat_meal",
			l_native_earth_citizen_should_eat_meal, top);
	registerFunction(L, "native_earth_citizen_social_visit",
			l_native_earth_citizen_social_visit, top);
	registerFunction(L, "native_earth_citizen_defer_workplace_search",
			l_native_earth_citizen_defer_workplace_search, top);
	registerFunction(L, "native_earth_citizen_rest_stand_valid",
			l_native_earth_citizen_rest_stand_valid, top);
	registerFunction(L, "native_earth_citizen_rest_bed_candidates",
			l_native_earth_citizen_rest_bed_candidates, top);
	registerFunction(
			L, "native_earth_citizen_rest_find", l_native_earth_citizen_rest_find, top);
	registerFunction(L, "native_earth_citizen_rest_context",
			l_native_earth_citizen_rest_context, top);
	registerFunction(
			L, "native_earth_citizen_lifecycle", l_native_earth_citizen_lifecycle, top);
	registerFunction(L, "native_earth_wildlife_api", l_native_earth_wildlife_api, top);
	registerFunction(L, "native_earth_wildlife_register_anchor_spawn_gates",
			l_native_earth_wildlife_register_anchor_spawn_gates, top);
	registerFunction(L, "native_earth_market_valid_counts",
			l_native_earth_market_valid_counts, top);
	registerFunction(L, "native_earth_market_valid_count_map",
			l_native_earth_market_valid_count_map, top);
	registerFunction(
			L, "native_earth_market_same_counts", l_native_earth_market_same_counts, top);
	registerFunction(L, "native_earth_market_valid_transition",
			l_native_earth_market_valid_transition, top);
	registerFunction(L, "native_earth_market_valid_changes",
			l_native_earth_market_valid_changes, top);
	registerFunction(L, "native_earth_market_plan_purchase",
			l_native_earth_market_plan_purchase, top);
	registerFunction(L, "native_earth_market_apply_changes",
			l_native_earth_market_apply_changes, top);
	registerFunction(
			L, "native_earth_market_reconcile", l_native_earth_market_reconcile, top);
	registerFunction(
			L, "native_earth_market_purchase", l_native_earth_market_purchase, top);
	registerFunction(L, "native_earth_market_offers", l_native_earth_market_offers, top);
	registerFunction(L, "native_earth_market_initial_counts",
			l_native_earth_market_initial_counts, top);
	registerFunction(
			L, "native_earth_market_valid_key", l_native_earth_market_valid_key, top);
	registerFunction(
			L, "native_earth_market_load_stock", l_native_earth_market_load_stock, top);
	registerFunction(
			L, "native_earth_market_write_stock", l_native_earth_market_write_stock, top);
	registerFunction(L, "native_earth_market_open", l_native_earth_market_open, top);
	registerFunction(L, "native_earth_market_recover_player",
			l_native_earth_market_recover_player, top);
	registerFunction(L, "native_earth_market_receive_fields",
			l_native_earth_market_receive_fields, top);
	registerFunction(
			L, "native_earth_market_restock", l_native_earth_market_restock, top);
	registerFunction(
			L, "native_earth_market_initialize", l_native_earth_market_initialize, top);
	registerFunction(
			L, "native_earth_citizen_venues", l_native_earth_citizen_venues, top);
	registerFunction(L, "native_earth_citizen_work_routes",
			l_native_earth_citizen_work_routes, top);
	registerFunction(
			L, "native_earth_citizen_routes", l_native_earth_citizen_routes, top);
	registerFunction(L, "native_earth_mob_route_settings_factory",
			l_native_earth_mob_route_settings_factory, top);
	registerFunction(L, "native_earth_citizen_actor_runtime_factory",
			l_native_earth_citizen_actor_runtime_factory, top);
	registerFunction(L, "native_earth_citizen_route_maintenance",
			l_native_earth_citizen_route_maintenance, top);
	registerFunction(L, "native_earth_citizen_release_route_actor",
			l_native_earth_citizen_release_route_actor, top);
	registerFunction(L, "native_earth_citizen_assign_home_leg",
			l_native_earth_citizen_assign_home_leg, top);
	registerFunction(L, "native_earth_citizen_home_goal_step",
			l_native_earth_citizen_home_goal_step, top);
	registerFunction(L, "native_earth_citizen_home_meal_step",
			l_native_earth_citizen_home_meal_step, top);
	registerFunction(L, "native_earth_citizen_weekend_leg_step",
			l_native_earth_citizen_weekend_leg_step, top);
	registerFunction(L, "native_earth_citizen_lunch_leg_step",
			l_native_earth_citizen_lunch_leg_step, top);
	registerFunction(L, "native_earth_citizen_work_leg_step",
			l_native_earth_citizen_work_leg_step, top);
	registerFunction(L, "native_earth_citizen_idle_route_step",
			l_native_earth_citizen_idle_route_step, top);
	registerFunction(L, "native_earth_citizen_schedule_context",
			l_native_earth_citizen_schedule_context, top);
	registerFunction(L, "native_earth_citizen_route_planning_steps",
			l_native_earth_citizen_route_planning_steps, top);
	registerFunction(
			L, "native_earth_citizen_route_tick", l_native_earth_citizen_route_tick, top);
	registerFunction(L, "native_earth_citizen_route_tick_factory",
			l_native_earth_citizen_route_tick_factory, top);
	registerFunction(L, "native_earth_citizen_interaction_reply",
			l_native_earth_citizen_interaction_reply, top);
	registerFunction(L, "native_earth_citizen_interaction_candidates",
			l_native_earth_citizen_interaction_candidates, top);
	registerFunction(L, "native_earth_citizen_interaction_register",
			l_native_earth_citizen_interaction_register, top);
	registerFunction(L, "native_earth_citizen_meal_stock_load",
			l_native_earth_citizen_meal_stock_load, top);
	registerFunction(L, "native_earth_citizen_meal_stock_prepare",
			l_native_earth_citizen_meal_stock_prepare, top);
	registerFunction(L, "native_earth_citizen_meal_stock_withdraw",
			l_native_earth_citizen_meal_stock_withdraw, top);
	registerFunction(L, "native_earth_citizen_meal_stock_register_commands",
			l_native_earth_citizen_meal_stock_register_commands, top);
	registerFunction(L, "native_earth_citizen_meal_stock_api",
			l_native_earth_citizen_meal_stock_api, top);
	registerFunction(L, "native_earth_citizen_inventory_at",
			l_native_earth_citizen_inventory_at, top);
	registerFunction(L, "native_earth_citizen_meal_stock_count",
			l_native_earth_citizen_meal_stock_count, top);
	registerFunction(L, "native_earth_citizen_meal_pending_stock",
			l_native_earth_citizen_meal_pending_stock, top);
	registerFunction(L, "native_earth_citizen_venue_assignment_step",
			l_native_earth_citizen_venue_assignment_step, top);
	registerFunction(L, "native_earth_citizen_venue_state_step",
			l_native_earth_citizen_venue_state_step, top);
	registerFunction(L, "native_earth_citizen_weekend_venue_selection",
			l_native_earth_citizen_weekend_venue_selection, top);
	registerFunction(L, "native_earth_citizen_resident_friend",
			l_native_earth_citizen_resident_friend, top);
	registerFunction(L, "native_earth_citizen_make_friends",
			l_native_earth_citizen_make_friends, top);
	registerFunction(
			L, "native_earth_citizen_friend_api", l_native_earth_citizen_friend_api, top);
	registerFunction(L, "native_earth_citizen_weekend_state",
			l_native_earth_citizen_weekend_state, top);
	registerFunction(L, "native_earth_citizen_weekend_change",
			l_native_earth_citizen_weekend_change, top);
	registerFunction(L, "native_earth_citizen_weekend_count",
			l_native_earth_citizen_weekend_count, top);
	registerFunction(L, "native_earth_citizen_weekend_api",
			l_native_earth_citizen_weekend_api, top);
	registerFunction(L, "native_earth_citizen_weekend_count_factory",
			l_native_earth_citizen_weekend_count_factory, top);
	registerFunction(L, "native_earth_citizen_sleep_visibility",
			l_native_earth_citizen_sleep_visibility, top);
	registerFunction(L, "native_earth_anchor_nearby_batches",
			l_native_earth_anchor_nearby_batches, top);
	registerFunction(L, "native_earth_anchor_nearby_query",
			l_native_earth_anchor_nearby_query, top);
	registerFunction(L, "native_earth_anchor_nearby_query_factory",
			l_native_earth_anchor_nearby_query_factory, top);
	registerFunction(L, "native_earth_anchor_query_helpers_factory",
			l_native_earth_anchor_query_helpers_factory, top);
	registerFunction(L, "native_earth_anchor_find_selected",
			l_native_earth_anchor_find_selected, top);
	registerFunction(L, "native_earth_anchor_debug_route_status",
			l_native_earth_anchor_debug_route_status, top);
	registerFunction(L, "native_earth_anchor_debug_species_status",
			l_native_earth_anchor_debug_species_status, top);
	registerFunction(L, "native_earth_anchor_debug_spawn_status",
			l_native_earth_anchor_debug_spawn_status, top);
	registerFunction(L, "native_earth_anchor_debug_register_command",
			l_native_earth_anchor_debug_register_command, top);
	registerFunction(L, "native_earth_citizen_register_runtime_steps",
			l_native_earth_citizen_register_runtime_steps, top);
	registerFunction(L, "native_earth_citizen_has_connected_street_destination",
			l_native_earth_citizen_has_connected_street_destination, top);
	registerFunction(L, "native_earth_position_key", l_native_earth_position_key, top);
	registerFunction(
			L, "native_earth_position_equal", l_native_earth_position_equal, top);
	registerFunction(L, "native_earth_anchor_debug_nearest",
			l_native_earth_anchor_debug_nearest, top);
	registerFunction(L, "native_earth_anchor_background_register_enqueue",
			l_native_earth_anchor_background_register_enqueue, top);
	registerFunction(L, "native_earth_anchor_storage_writer",
			l_native_earth_anchor_storage_writer, top);
	registerFunction(L, "native_earth_anchor_storage_delete_api",
			l_native_earth_anchor_storage_delete_api, top);
	registerFunction(
			L, "native_earth_anchor_chunk_key", l_native_earth_anchor_chunk_key, top);
	registerFunction(L, "native_earth_anchor_admin_start_rebuild",
			l_native_earth_anchor_admin_start_rebuild, top);
	registerFunction(L, "native_earth_anchor_admin_validate_rebuild",
			l_native_earth_anchor_admin_validate_rebuild, top);
	registerFunction(L, "native_earth_anchor_admin_save_rebuild",
			l_native_earth_anchor_admin_save_rebuild, top);
	registerFunction(L, "native_earth_anchor_admin_restore_rebuild",
			l_native_earth_anchor_admin_restore_rebuild, top);
	registerFunction(L, "native_earth_anchor_admin_poll_rebuild",
			l_native_earth_anchor_admin_poll_rebuild, top);
	registerFunction(L, "native_earth_anchor_admin_accept_rebuild_result",
			l_native_earth_anchor_admin_accept_rebuild_result, top);
	registerFunction(L, "native_earth_anchor_admin_advance_rebuild",
			l_native_earth_anchor_admin_advance_rebuild, top);
	registerFunction(
			L, "native_earth_anchor_admin_step", l_native_earth_anchor_admin_step, top);
	registerFunction(L, "native_earth_anchor_admin_poll_current",
			l_native_earth_anchor_admin_poll_current, top);
	registerFunction(L, "native_earth_anchor_admin_register_runtime_step",
			l_native_earth_anchor_admin_register_runtime_step, top);
	registerFunction(L, "native_earth_anchor_admin_register_commands",
			l_native_earth_anchor_admin_register_commands, top);
	registerFunction(
			L, "native_earth_anchor_chunk_axis", l_native_earth_anchor_chunk_axis, top);
	registerFunction(
			L, "native_earth_anchor_chunk_min", l_native_earth_anchor_chunk_min, top);
	registerFunction(L, "native_earth_anchor_valid_bounds",
			l_native_earth_anchor_valid_bounds, top);
	registerFunction(
			L, "native_earth_anchor_clear_batch", l_native_earth_anchor_clear_batch, top);
	registerFunction(
			L, "native_earth_anchor_add_batch", l_native_earth_anchor_add_batch, top);
	registerFunction(L, "native_earth_anchor_chunk_query_factory",
			l_native_earth_anchor_chunk_query_factory, top);
	registerFunction(L, "native_earth_anchor_accept_batch",
			l_native_earth_anchor_accept_batch, top);
	registerFunction(L, "native_earth_anchor_validate_batch",
			l_native_earth_anchor_validate_batch, top);
	registerFunction(L, "native_earth_anchor_background_enqueue",
			l_native_earth_anchor_background_enqueue, top);
	registerFunction(L, "native_earth_anchor_background_step",
			l_native_earth_anchor_background_step, top);
	registerFunction(L, "native_earth_anchor_generated_register",
			l_native_earth_anchor_generated_register, top);
	registerFunction(L, "native_earth_anchor_chunk_cached",
			l_native_earth_anchor_chunk_cached, top);
	registerFunction(
			L, "native_earth_anchor_load_batch", l_native_earth_anchor_load_batch, top);
	registerFunction(L, "native_earth_anchor_cache_identity",
			l_native_earth_anchor_cache_identity, top);
	registerFunction(L, "native_earth_anchor_cache_context",
			l_native_earth_anchor_cache_context, top);
	registerFunction(L, "native_earth_anchor_persist_index",
			l_native_earth_anchor_persist_index, top);
	registerFunction(L, "native_earth_anchor_remove_persistent",
			l_native_earth_anchor_remove_persistent, top);
	registerFunction(
			L, "native_earth_anchor_save_batch", l_native_earth_anchor_save_batch, top);
	registerFunction(
			L, "native_earth_anchor_load_index", l_native_earth_anchor_load_index, top);
	registerFunction(L, "native_earth_anchor_save_rebuild",
			l_native_earth_anchor_save_rebuild, top);
	registerFunction(L, "native_earth_anchor_clear_rebuild",
			l_native_earth_anchor_clear_rebuild, top);
	registerFunction(
			L, "native_earth_anchor_dense_size", l_native_earth_anchor_dense_size, top);
	registerFunction(L, "native_earth_anchor_background_queue",
			l_native_earth_anchor_background_queue, top);
	registerFunction(L, "native_earth_anchor_background_fail",
			l_native_earth_anchor_background_fail, top);
	registerFunction(L, "native_earth_anchor_background_result",
			l_native_earth_anchor_background_result, top);
	registerFunction(L, "native_earth_anchor_background_restore",
			l_native_earth_anchor_background_restore, top);
	registerFunction(L, "native_earth_anchor_background_finish",
			l_native_earth_anchor_background_finish, top);
	registerFunction(L, "native_earth_anchor_background_skip_cached",
			l_native_earth_anchor_background_skip_cached, top);
	registerFunction(L, "native_earth_anchor_background_request",
			l_native_earth_anchor_background_request, top);
	registerFunction(L, "native_earth_anchor_background_timeout",
			l_native_earth_anchor_background_timeout, top);
	registerFunction(L, "native_earth_anchor_background_poll",
			l_native_earth_anchor_background_poll, top);
	registerFunction(L, "native_earth_anchor_storage_delete",
			l_native_earth_anchor_storage_delete, top);
	registerFunction(L, "native_earth_mob_remember_venue_failure",
			l_native_earth_mob_remember_venue_failure, top);
	registerFunction(L, "native_earth_mob_remember_route_failure",
			l_native_earth_mob_remember_route_failure, top);
	registerFunction(
			L, "native_earth_mob_venue_routes", l_native_earth_mob_venue_routes, top);
	registerFunction(L, "native_village_record_route_failure",
			l_native_village_record_route_failure, top);
	registerFunction(L, "native_village_record_pickup_failure",
			l_native_village_record_pickup_failure, top);
	registerFunction(L, "native_village_copy_job", l_native_village_copy_job, top);
	registerFunction(L, "native_village_job_field", l_native_village_job_field, top);
	registerFunction(L, "native_village_select_resident_role",
			l_native_village_select_resident_role, top);
	registerFunction(L, "native_village_stock_pending_slots",
			l_native_village_stock_pending_slots, top);
	registerFunction(
			L, "native_village_food_reserve", l_native_village_food_reserve, top);
	registerFunction(
			L, "native_village_stock_inputs", l_native_village_stock_inputs, top);
	registerFunction(
			L, "native_village_stock_shortages", l_native_village_stock_shortages, top);
	registerFunction(
			L, "native_village_apply_stow_plan", l_native_village_apply_stow_plan, top);
	registerFunction(
			L, "native_village_apply_take_plan", l_native_village_apply_take_plan, top);
	registerFunction(L, "native_village_select_reservation_slots",
			l_native_village_select_reservation_slots, top);
	registerFunction(L, "native_village_validate_sapling_reservation",
			l_native_village_validate_sapling_reservation, top);
	registerFunction(L, "native_village_find_unreserved_slot",
			l_native_village_find_unreserved_slot, top);
	registerFunction(L, "native_village_stockpile_target_in_range",
			l_native_village_stockpile_target_in_range, top);
	registerFunction(L, "native_village_unmet_stock_count",
			l_native_village_unmet_stock_count, top);
	registerFunction(
			L, "native_village_resident_carry", l_native_village_resident_carry, top);
	registerFunction(L, "native_village_build_batch_items",
			l_native_village_build_batch_items, top);
	registerFunction(L, "native_village_store_load", l_native_village_store_load, top);
	registerFunction(L, "native_village_store_save", l_native_village_store_save, top);
	registerFunction(
			L, "native_village_store_exists", l_native_village_store_exists, top);
	registerFunction(
			L, "native_village_store_job_field", l_native_village_store_job_field, top);
	registerFunction(L, "native_village_store_record_route_failure",
			l_native_village_store_record_route_failure, top);
	registerFunction(L, "native_village_store_record_pickup_failure",
			l_native_village_store_record_pickup_failure, top);
	registerFunction(L, "native_village_store_harvest_drop_owned",
			l_native_village_store_harvest_drop_owned, top);
	registerFunction(L, "native_village_store_resident_carry",
			l_native_village_store_resident_carry, top);
	registerFunction(L, "native_village_store_field", l_native_village_store_field, top);
	registerFunction(L, "native_village_store_set_job_fields",
			l_native_village_store_set_job_fields, top);
	registerFunction(
			L, "native_village_store_job_fields", l_native_village_store_job_fields, top);
	registerFunction(L, "native_village_store_set_resident_fields",
			l_native_village_store_set_resident_fields, top);
	registerFunction(L, "native_village_store_clear_job_fields",
			l_native_village_store_clear_job_fields, top);
	registerFunction(
			L, "native_village_store_remove_job", l_native_village_store_remove_job, top);
	registerFunction(L, "native_village_store_job", l_native_village_store_job, top);
	registerFunction(L, "native_village_store_stock_pending_slots",
			l_native_village_store_stock_pending_slots, top);
	registerFunction(
			L, "native_village_store_append_job", l_native_village_store_append_job, top);
	registerFunction(L, "native_village_store_append_job_unique",
			l_native_village_store_append_job_unique, top);
	registerFunction(L, "native_village_store_update_gather_priorities",
			l_native_village_store_update_gather_priorities, top);
	registerFunction(L, "native_village_store_set_stock_targets",
			l_native_village_store_set_stock_targets, top);
	registerFunction(
			L, "native_village_store_create", l_native_village_store_create, top);
	registerFunction(L, "native_village_store_set_resource_areas",
			l_native_village_store_set_resource_areas, top);
	registerFunction(L, "native_village_store_remove_jobs_by_field",
			l_native_village_store_remove_jobs_by_field, top);
	registerFunction(L, "native_village_store_refresh_need_priorities",
			l_native_village_store_refresh_need_priorities, top);
	registerFunction(
			L, "native_village_store_resident", l_native_village_store_resident, top);
	registerFunction(L, "native_village_store_has_job_field",
			l_native_village_store_has_job_field, top);
	registerFunction(L, "native_village_store_append_job_dependent",
			l_native_village_store_append_job_dependent, top);
	registerFunction(L, "native_village_store_link_job_prerequisite",
			l_native_village_store_link_job_prerequisite, top);
	registerFunction(L, "native_village_store_unlink_job_prerequisite",
			l_native_village_store_unlink_job_prerequisite, top);
	registerFunction(L, "native_village_store_retire_job_prerequisite",
			l_native_village_store_retire_job_prerequisite, top);
	registerFunction(L, "native_village_store_add_job_prerequisite",
			l_native_village_store_add_job_prerequisite, top);
	registerFunction(
			L, "native_village_store_enqueue", l_native_village_store_enqueue, top);
	registerFunction(
			L, "native_village_store_job_count", l_native_village_store_job_count, top);
	registerFunction(L, "native_village_store_add_resident",
			l_native_village_store_add_resident, top);
	registerFunction(L, "native_village_store_ensure_stock_target",
			l_native_village_store_ensure_stock_target, top);
	registerFunction(L, "native_village_store_jobs", l_native_village_store_jobs, top);
	registerFunction(L, "native_village_store_clear_fields",
			l_native_village_store_clear_fields, top);
	registerFunction(L, "native_village_store_set_project_fields",
			l_native_village_store_set_project_fields, top);
	registerFunction(L, "native_village_store_clear_project_fields",
			l_native_village_store_clear_project_fields, top);
	registerFunction(L, "native_village_store_mark_exhausted_quarry",
			l_native_village_store_mark_exhausted_quarry, top);
	registerFunction(L, "native_village_store_reconcile_crop_plant",
			l_native_village_store_reconcile_crop_plant, top);
	registerFunction(L, "native_village_store_mark_perimeter_salvage",
			l_native_village_store_mark_perimeter_salvage, top);
	registerFunction(L, "native_village_store_clear_returned_planting",
			l_native_village_store_clear_returned_planting, top);
	registerFunction(L, "native_village_store_get_stockpile",
			l_native_village_store_get_stockpile, top);
	registerFunction(L, "native_village_store_bind_stockpile",
			l_native_village_store_bind_stockpile, top);
	registerFunction(L, "native_village_store_set_village_fields",
			l_native_village_store_set_village_fields, top);
	registerFunction(L, "native_village_store_clear_resident_fields",
			l_native_village_store_clear_resident_fields, top);
	registerFunction(L, "native_village_store_append_job_to_source",
			l_native_village_store_append_job_to_source, top);
	registerFunction(
			L, "native_village_store_fields", l_native_village_store_fields, top);
	registerFunction(
			L, "native_village_store_job_id", l_native_village_store_job_id, top);
	registerFunction(L, "native_village_blocked_route_delay",
			l_native_village_blocked_route_delay, top);
	registerFunction(
			L, "native_village_postpone_retry", l_native_village_postpone_retry, top);
	registerFunction(L, "native_village_inspect_grade_change",
			l_native_village_inspect_grade_change, top);
	registerFunction(L, "native_village_harvest_drop_owned",
			l_native_village_harvest_drop_owned, top);
	registerFunction(L, "native_village_collect_harvest_drops",
			l_native_village_collect_harvest_drops, top);
	registerFunction(L, "native_mob_spawn_marker_prune_candidates",
			l_native_mob_spawn_marker_prune_candidates, top);
	registerFunction(
			L, "native_mob_spawn_marker_counts", l_native_mob_spawn_marker_counts, top);
	registerFunction(
			L, "native_mob_spawn_marker_prune", l_native_mob_spawn_marker_prune, top);
	registerFunction(L, "native_mob_spawn_marker_rollback_many",
			l_native_mob_spawn_marker_rollback_many, top);
	registerFunction(
			L, "native_mob_spawn_marker_index", l_native_mob_spawn_marker_index, top);
	registerFunction(L, "native_mob_spawn_marker_index_reserve",
			l_native_mob_spawn_marker_index_reserve, top);
	registerFunction(L, "native_mob_spawn_marker_index_sync",
			l_native_mob_spawn_marker_index_sync, top);
	registerFunction(L, "native_mob_spawn_marker_serialize",
			l_native_mob_spawn_marker_serialize, top);
	registerFunction(L, "native_mob_spawn_marker_save_verified",
			l_native_mob_spawn_marker_save_verified, top);
	registerFunction(L, "native_mob_spawn_marker_prune_and_save",
			l_native_mob_spawn_marker_prune_and_save, top);
	registerFunction(L, "native_mob_spawn_marker_retire_and_save",
			l_native_mob_spawn_marker_retire_and_save, top);
	registerFunction(L, "native_mob_spawn_marker_mutate_and_save",
			l_native_mob_spawn_marker_mutate_and_save, top);
	registerFunction(L, "native_mob_spawn_marker_begin_and_save",
			l_native_mob_spawn_marker_begin_and_save, top);
	registerFunction(
			L, "native_mob_spawn_marker_load", l_native_mob_spawn_marker_load, top);
	registerFunction(L, "native_mob_spawn_marker_deserialize",
			l_native_mob_spawn_marker_deserialize, top);
	registerFunction(L, "native_mob_spawn_marker_has_identity",
			l_native_mob_spawn_marker_has_identity, top);
	registerFunction(L, "native_mob_spawn_marker_retire_guid",
			l_native_mob_spawn_marker_retire_guid, top);
	registerFunction(L, "native_mob_spawn_marker_retire_rollback",
			l_native_mob_spawn_marker_retire_rollback, top);
	registerFunction(
			L, "native_mob_spawn_marker_mutate", l_native_mob_spawn_marker_mutate, top);
	registerFunction(L, "native_mob_spawn_marker_rollback",
			l_native_mob_spawn_marker_rollback, top);
	registerFunction(
			L, "native_mob_spawn_marker_resolve", l_native_mob_spawn_marker_resolve, top);
	registerFunction(L, "native_mob_spawn_marker_resolve_and_save",
			l_native_mob_spawn_marker_resolve_and_save, top);
	registerFunction(
			L, "native_mob_spawn_commit_group", l_native_mob_spawn_commit_group, top);
	registerFunction(
			L, "native_mob_spawn_abort_group", l_native_mob_spawn_abort_group, top);
	registerFunction(
			L, "native_mob_spawn_begin_group", l_native_mob_spawn_begin_group, top);
	registerFunction(L, "native_mob_configure_brain", l_native_mob_configure_brain, top);
	registerFunction(
			L, "native_mob_spawn_cycle_limits", l_native_mob_spawn_cycle_limits, top);
	registerFunction(
			L, "get_native_mob_player_positions", l_get_native_mob_player_positions, top);
	registerFunction(
			L, "native_mob_next_spawn_block", l_native_mob_next_spawn_block, top);
	registerFunction(L, "native_mob_next_available_spawn_block",
			l_native_mob_next_available_spawn_block, top);
	registerFunction(
			L, "native_mob_select_spawn_block", l_native_mob_select_spawn_block, top);
	registerFunction(L, "native_mob_spawn_column", l_native_mob_spawn_column, top);
	registerFunction(
			L, "native_mob_spawn_column_batch", l_native_mob_spawn_column_batch, top);
	registerFunction(L, "native_mob_spawn_attempt", l_native_mob_spawn_attempt, top);
	registerFunction(
			L, "native_mob_spawn_attempt_group", l_native_mob_spawn_attempt_group, top);
	registerFunction(
			L, "native_mob_command_spawn_column", l_native_mob_command_spawn_column, top);
	registerFunction(L, "native_mob_command_spawn", l_native_mob_command_spawn, top);
	registerFunction(
			L, "native_mob_command_spawn_args", l_native_mob_command_spawn_args, top);
	registerFunction(
			L, "native_mob_command_info_args", l_native_mob_command_info_args, top);
	registerFunction(L, "native_mob_command_info_candidates",
			l_native_mob_command_info_candidates, top);
	registerFunction(
			L, "native_mob_command_info_genes", l_native_mob_command_info_genes, top);
	registerFunction(L, "native_mob_command_info_exposure",
			l_native_mob_command_info_exposure, top);
	registerFunction(L, "native_mob_command_info_reproduction",
			l_native_mob_command_info_reproduction, top);
	registerFunction(L, "native_mob_command_info_identity",
			l_native_mob_command_info_identity, top);
	registerFunction(L, "native_mob_command_info_location",
			l_native_mob_command_info_location, top);
	registerFunction(
			L, "native_mob_command_info_rows", l_native_mob_command_info_rows, top);
	registerFunction(
			L, "native_mob_command_info_status", l_native_mob_command_info_status, top);
	registerFunction(L, "native_mob_command_info_response",
			l_native_mob_command_info_response, top);
	registerFunction(L, "register_native_mob_info_command",
			l_register_native_mob_info_command, top);
	registerFunction(L, "native_mob_command_spawn_placement",
			l_native_mob_command_spawn_placement, top);
	registerFunction(
			L, "native_mob_command_spawn_result", l_native_mob_command_spawn_result, top);
	registerFunction(
			L, "native_mob_spawn_biome_name", l_native_mob_spawn_biome_name, top);
	registerFunction(
			L, "native_mob_spawn_surface_depth", l_native_mob_spawn_surface_depth, top);
	registerFunction(L, "native_mob_spawn_entrance", l_native_mob_spawn_entrance, top);
	registerFunction(L, "native_mob_spawn_context_entrance",
			l_native_mob_spawn_context_entrance, top);
	registerFunction(L, "native_mob_spawn_context_lava_edge",
			l_native_mob_spawn_context_lava_edge, top);
	registerFunction(
			L, "native_mob_spawn_surface_slope", l_native_mob_spawn_surface_slope, top);
	registerFunction(
			L, "native_mob_spawn_water_depth", l_native_mob_spawn_water_depth, top);
	registerFunction(L, "native_mob_spawn_roof", l_native_mob_spawn_roof, top);
	registerFunction(L, "native_mob_spawn_geometry", l_native_mob_spawn_geometry, top);
	registerFunction(L, "native_mob_spawn_lava_edge", l_native_mob_spawn_lava_edge, top);
	registerFunction(
			L, "native_mob_spawn_liquid_sample", l_native_mob_spawn_liquid_sample, top);
	registerFunction(
			L, "native_mob_spawn_biome_matches", l_native_mob_spawn_biome_matches, top);
	registerFunction(L, "native_mob_spawn_context_biome_matches",
			l_native_mob_spawn_context_biome_matches, top);
	registerFunction(L, "native_mob_spawn_collision", l_native_mob_spawn_collision, top);
	registerFunction(L, "native_mob_spawn_volume", l_native_mob_spawn_volume, top);
	registerFunction(L, "native_mob_spawn_support", l_native_mob_spawn_support, top);
	registerFunction(L, "native_mob_spawn_validate_candidate",
			l_native_mob_spawn_validate_candidate, top);
	registerFunction(L, "native_mob_spawn_validate_candidate_at",
			l_native_mob_spawn_validate_candidate_at, top);
	registerFunction(
			L, "native_mob_standing_candidates", l_native_mob_standing_candidates, top);
	registerFunction(L, "find_native_nodes_in_area", l_find_native_nodes_in_area, top);
	registerFunction(L, "native_mob_node_snapshots", l_native_mob_node_snapshots, top);
	registerFunction(
			L, "get_native_mob_level_sample", l_get_native_mob_level_sample, top);
	registerFunction(L, "native_mob_level_report", l_native_mob_level_report, top);
	registerFunction(L, "get_native_mob_birth_journal_status",
			l_get_native_mob_birth_journal_status, top);
	registerFunction(
			L, "retry_native_mob_birth_journal", l_retry_native_mob_birth_journal, top);
	registerFunction(L, "native_mob_has_ground_path", l_native_mob_has_ground_path, top);
	registerFunction(
			L, "native_mob_has_ground_paths", l_native_mob_has_ground_paths, top);
	registerFunction(L, "native_mob_ground_path_costs_sync",
			l_native_mob_ground_path_costs_sync, top);
	registerFunction(
			L, "native_mob_has_ground_paths_to", l_native_mob_has_ground_paths_to, top);
	registerFunction(L, "native_mob_first_reachable_position",
			l_native_mob_first_reachable_position, top);
	registerFunction(
			L, "native_mob_ground_path_costs", l_native_mob_ground_path_costs, top);
	registerFunction(L, "native_mob_cancel_ground_path_costs",
			l_native_mob_cancel_ground_path_costs, top);
	registerFunction(L, "is_native_mob_spawn_block_active",
			l_is_native_mob_spawn_block_active, top);
	registerFunction(L, "native_mob_trace_enabled", l_native_mob_trace_enabled, top);
	registerFunction(L, "get_native_mob_heat", l_get_native_mob_heat, top);
	registerFunction(L, "get_native_mob_climate", l_get_native_mob_climate, top);
	registerFunction(L, "native_mob_spawn_climate_context",
			l_native_mob_spawn_climate_context, top);
	registerFunction(L, "get_native_mob_humidity", l_get_native_mob_humidity, top);
	registerFunction(L, "can_feed_native_mob", l_can_feed_native_mob, top);
	registerFunction(L, "feed_native_mob", l_feed_native_mob, top);
	registerFunction(L, "feed_native_mob_once", l_feed_native_mob_once, top);
}
