// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "server/fm_mob_sao_runtime.h"
#include "server/fm_village_brain.h"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class FmMobSAO final : public FmMobSAORuntime
{
	friend class FmMobEnvironment;
	friend class TestFmMobLifecycle;

public:
	using StaticDataTag = FmMobSAOState::StaticDataTag;

	FmMobSAO(ServerEnvironment *env, v3opos_t pos, const std::string &name,
			bool wild = false, const std::string &initial_state = "",
			const FmMobInstanceOverrides &overrides = {},
			std::shared_ptr<const fm_mob_brain::Model> inherited_brain = {},
			std::uint64_t birth_identity = 0, FmMobGenome inherited_genome = {},
			std::array<std::string, 2> parent_guids = {},
			std::string legacy_source_guid = {},
			std::shared_ptr<const fm_mob_brain::ModelV2> inherited_brain_v2 = {});
	FmMobSAO(ServerEnvironment *env, v3f pos, const std::string &data, StaticDataTag);
	~FmMobSAO() override;

	ActiveObjectType getType() const override { return ACTIVEOBJECT_TYPE_FM_MOB; }
	void addedToEnvironment(u32 dtime_s) override;
	void removingFromEnvironment() override { clearPerceptionSnapshot(); }
	void step(float dtime, bool send_recommended) override;
	bool isStaticAllowed() const override;
	u32 punch(v3f dir, const ToolCapabilities &toolcap,
			ServerActiveObject *puncher = nullptr,
			float time_from_last_punch = 1000000.0f, u16 initial_wear = 0) override;
	void rightClick(ServerActiveObject *clicker) override;
	void clearPerceptionSnapshot()
	{
		m_nearby_objects.clear();
		m_perception_snapshot_valid = false;
	}
	void setHP(s32 hp, const PlayerHPChangeReason &reason) override;
	ItemStack getWieldedItem(
			ItemStack *selected, ItemStack *hand = nullptr) const override;
	bool setWieldedItem(const ItemStack &item) override;
	bool isHerdCompatibleWith(const FmMobSAO &other) const;
	std::vector<std::pair<std::string, float>> getStats() const;
	bool setStat(const std::string &id, float value);
	bool hasRecentPlayerAttacker(const std::string &player_name) const;
	void runScheduledDecision();
	float getWaterImmersion() const;
	bool hasWaterImmersionSample() const;
	float getHomeDistanceNormalized() const;
	std::string getBrainTreeProfile() const;
	bool hasBrainFollowLeaf() const
	{
		return m_definition->brain_schema == "fmb3" && m_behavior_tree.allows_follow;
	}
	bool setVillageResting(bool resting);
	fm_village_brain::Activity applyVillageActivity(
			fm_village_brain::TreeKind tree, fm_village_brain::Activity selected);
	bool applyVillageMandatory(
			fm_village_brain::TreeKind tree, fm_village_brain::Mandatory mandatory);
	bool isAdultForMating() const;
	std::string getSelectedTarget() const;
	bool canFeedFoodItem(const ItemStack &food) const;
	bool matchesFoodDiet(const ItemStack &food) const;
	bool takeNativeFoodItem(u16 item_id, ItemStack *consumed, bool *item_empty,
			bool *handled, bool defer_static_sync);
	bool feedFoodItem(const ItemStack &food);
	bool feedFoodItemOnce(const ItemStack &food, const std::string &receipt_id);
	bool commitBirth(FmMobSAO &partner, std::uint64_t birth_id = 0);
	bool canApplyBirthReceipt(std::uint64_t birth_id, u32 expected_birth_count) const;
	bool applyBirthReceipt(std::uint64_t birth_id, u32 expected_birth_count);
	bool canMateWith(const FmMobSAO &other) const;
	bool canMateWithDeferredBirth(const FmMobSAO &other, std::uint64_t birth_id) const;
	using FmMobSAOState::hasPendingBirthFrom;
	bool hasPendingBirthFrom(const FmMobSAO &partner) const
	{
		return m_birth_pending && m_mate_id == partner.getId() &&
			   m_mate_guid == partner.getGUID();
	}
	bool isLogSelected(FmMobTraceFamily family = FmMobTraceFamily::Lifecycle) const;
	void failBirth(const std::string &reason);
	void cancelMating();
	void playDefinitionSound(const std::string &name, float gain, float distance,
			const v3opos_t &position) const;
	bool matchesHuntPlayerPolicy(const v3opos_t &target_position) const;
	bool matchesHuntPlayerRule(const v3opos_t &position, bool is_target) const;
	bool startTaskMovement(const v3opos_t &target, float reach);
	void cancelTaskMovement();

protected:
	void onMarkedForDeactivation() override;
	void onMarkedForRemoval() override;
	std::string getStaticState() const override;

private:
	void syncStaticState();
	bool persistStaticState();
	bool validateSpawnPosition();
	void updateFlightMovement(float dtime);
	u32 nextRandom();
	void updateWalkVelocity();
	v3f limitWalkTurn(const v3f &direction, float elapsed);
	void faceMovementDirection(const v3f &velocity);
	void updateDecision();
	void tickWildlifeDecisionTreeNode();
	bool tickBehaviorTreeFallback();
	void prepareDecisionTreeNode();
	bool evaluateFoodNeedTreeNode() const;
	ActivityNeeds evaluateActivityNeedsTreeNode(bool needs_food) const;
	bool tickSpeciesActivityTreeNode(const v3opos_t &position, bool needs_food,
			bool can_collect_food, bool activity_time_open);
	void tickWildlifeActivityTreeNode(
			const v3opos_t &position, const std::vector<ServerActiveObjectPtr> &nearby);
	void tickLatePriorityTreeNode(const v3opos_t &position, bool hunt_time_open,
			const std::vector<ServerActiveObjectPtr> &nearby);
	void tickThreatResponseTreeNode(
			const v3opos_t &position, const ThreatSelection &selection);
	bool tickWildlifeActionTreeLeaf(fm_mob_brain::Goal goal, bool fallback,
			ServerActiveObject *food, bool has_node_food,
			const v3pos_t &node_food_position);
	bool tickShelterTreeLeaf();
	bool tickWanderTreeLeaf(bool fallback);
	bool tickRegroupTreeLeaf();
	bool findCurrentHerdTarget(v3opos_t *target) const;
	bool tickForageTreeLeaf(ServerActiveObject *food, bool has_node_food,
			const v3pos_t &node_food_position);
	bool tickNodeForageTreeLeaf(
			const v3pos_t &node_food_position, bool has_node_food, float node_distance);
	bool tickDenCacheRetrieveTreeLeaf(const v3opos_t &position, bool needs_food,
			float item_distance, float node_distance);
	bool tickReturnHomeTreeLeaf(
			const char *goal, float radius, bool rest_at_home = false);
	bool tickMandatoryHomeTreeLeaf(const v3opos_t &position, bool hunt_time_open);
	bool tickThermalSafetyTreeLeaf(const v3opos_t &position);
	void tickThreatFleeTreeLeaf(bool water_refuge_found, const v3opos_t &water_refuge,
			bool den_escape_found, const v3opos_t &den_escape_target,
			bool cover_route_found, const v3f &cover_direction, const v3opos_t &position,
			const char *threat_relation, bool den_validated, bool den_is_safer);
	bool tickHuntRecoveryTreeLeaf(const v3opos_t &position);
	bool tickHuntWithdrawTreeLeaf();
	bool tickTaskMovementTreeLeaf(const v3opos_t &position);
	bool tickRoostTreeLeaf(const v3opos_t &position, bool needs_food);
	bool tickWaterEmergencyTreeLeaf();
	bool tickWaterNavigationTreeLeaf(const v3opos_t &position);
	bool tickSpeciesRestTreeLeaf(const v3opos_t &position, bool needs_food,
			bool can_collect_food, bool activity_time_open);
	bool tickFollowTreeLeaf(const v3opos_t &position, bool commit_movement = true);
	bool tickSelectedFollowTreeLeaf(const v3opos_t &position, ServerActiveObject *target,
			std::string_view target_guid, bool commit_movement = true);
	bool tickHerdTreeLeaf(const v3opos_t &position);
	bool tickParentFollowTreeLeaf(const v3opos_t &position);
	bool tickFoodAndHuntTree(const v3opos_t &position, bool needs_food,
			bool can_collect_food, bool hunt_time_open,
			const std::vector<ServerActiveObjectPtr> &nearby);
	bool tickHuntSelectionTreeLeaf(const v3opos_t &position, bool needs_food,
			bool hunt_time_open, bool retaliating);
	bool tickSelectedHuntTargetTreeLeaf(ServerActiveObject *prey, float distance,
			const std::vector<PreyCandidate> &candidates, const v3opos_t &position,
			bool needs_food, bool retaliating);
	void refreshPerceptionTreeNode(const v3opos_t &position, float active_flee_radius);
	ThreatSelection selectThreatTreeNode(const std::vector<ServerActiveObjectPtr> &nearby,
			const v3opos_t &position, float active_flee_radius);
	ThreatRouteSelection selectThreatRouteTreeNode(const v3opos_t &position);
	void collectHuntAllyCandidates(const v3opos_t &position);
	std::vector<PreyCandidate> &collectHuntCandidates(
			const v3opos_t &position, bool retaliating);
	void considerHuntPrioritySwitch(
			const std::vector<PreyCandidate> &candidates, bool retaliating);
	HuntTargetSelection validateHuntCandidates(
			const std::vector<PreyCandidate> &candidates, const v3opos_t &position,
			bool retaliating);
	bool tickHuntPursuitTreeLeaf(
			ServerActiveObject *prey, const v3opos_t &prey_position, float distance);
	bool tickPreyMemoryTreeLeaf(
			const v3opos_t &position, bool needs_food, bool retaliating);
	void moveHome(const v3opos_t &home);
	bool tryFindRatDen(const v3pos_t &position);
	void updateStats(float dtime);
	bool seekWater(const v3opos_t &position);
	void updateWeather(float dtime);
	void updateBreathing(float dtime);
	bool sampleWaterDepth(const v3opos_t &position, float *depth);
	void applyFallDamage(const CollisionMoveResult &movement, bool was_supported);
	std::string getWorkerOwner() const;
	bool publishAlarm(const v3opos_t &source_position, const v3opos_t &threat_position,
			const std::string &threat_guid = {});
	void tracePathEvent(const char *event, const char *mode, u32 request_id,
			const v3pos_t &start, const v3pos_t &target, const char *outcome,
			std::size_t waypoints = 0, std::size_t expansions = 0,
			double elapsed_ms = 0.0, const std::string &detail = {}) const;
	void tracePathSegmentRejected(const char *mode, u32 request_id, const v3pos_t &start,
			const v3pos_t &target, const char *reason) const;
	u32 consumeFilteredLogs(FmMobTraceFamily family) const;
	void tracePendingPathCancellation();
	void promoteToNearTier();
	float getHerdStrength() const;
	float getHerdSpacing() const;
	bool updateMating(const std::vector<ServerActiveObjectPtr> &nearby);
	size_t chooseBirthPositions(
			const FmMobSAO &partner, std::array<v3opos_t, 9> *positions) const;

	bool needsStatFood() const;
	bool canBenefitStat() const;
	std::size_t findStat(const std::string &id) const;
	void updateGrowth(float elapsed);
	void setGrowthScale(float scale);
	void refreshDistanceTier();
	bool hasGroundSupport(const v3opos_t &position) const;
	bool isFlightClearAt(const v3opos_t &position);
	bool isAvoidedAt(const v3opos_t &position);
	bool isHardUnsafeAt(const v3opos_t &position);
	bool hasHuntCoverAt(const v3opos_t &position) const;
	float softAvoidanceCostAt(const v3opos_t &position);
	void refreshHazardSnapshot(const v3opos_t &position);
	float softHazardAvoidanceCostAt(const v3opos_t &position) const;
	void appendHazardAvoidanceCosts(
			std::vector<FmMobPathObjectAvoidance> *avoidance) const;
	bool hasObjectAvoidanceSelectors() const;
	bool matchesAvoidanceTarget(ServerActiveObject *object);
	bool isObjectAvoidedAt(const v3opos_t &position);
	float softObjectAvoidanceCostAt(const v3opos_t &position);
	bool hasSoftMovementAvoidance() const;
	bool isDangerousAt(const v3opos_t &position);
	bool canSwimAt(const v3opos_t &position, const aabb3f &box);
	bool canNavigateWaterAt(
			const v3opos_t &position, const aabb3f &box, bool reject_hazards);
	bool canSwimAtImpl(const v3opos_t &position, const aabb3f &box, bool check_avoidance,
			bool reject_hazards);
	void updateAmphibiousMode();
	void updateAmphibiousMode(const v3opos_t &position, const aabb3f &box);
	bool usesWaterMovement() const;
	ContactStateSample sampleContactState(const v3opos_t &position, bool sample_water,
			bool sample_lava, bool sample_contact, bool stop_on_invalid_water = false,
			bool sample_navigation = false);
	bool findWaterFleeRefuge(
			const v3opos_t &threat_position, FmMobSAO *predator, v3opos_t *refuge);
	float sampleWaterImmersion(const v3opos_t &position, bool *available,
			float *liquid_heat_offset = nullptr) const;
	bool sampleNearbyLava(pos_t radius, bool *available);
	bool sampleHeatAt(const v3pos_t &position, float *heat);
	bool seekPreferredWaterDepth(const v3opos_t &position);
	bool thermalShelterIsUrgent() const;
	bool seekComfortTemperature(const v3opos_t &position);
	bool seekLavaHabitatExit(const v3opos_t &position);
	bool findHuntRecoveryCover(const v3opos_t &position);
	bool findHeatRestCover(const v3opos_t &position);
	bool isHeatRestCoverValid(const v3opos_t &position);
	bool seekBreathableWaterSurface(const v3opos_t &position);
	bool seekBreathableGroundExit(const v3opos_t &position,
			v3pos_t *ground_goal = nullptr, v3pos_t *water_approach = nullptr);
	bool isWalkingToShore() const
	{
		return (m_seeking_air && m_breath_escape_goal_is_ground &&
					   !m_breath_escape_has_water_approach) ||
			   m_hunt_shore_ground_leg;
	}
	bool seekSafeWater();
	bool canEatItemAt(const v3opos_t &position);
	bool canWalkToward(const v3f &direction);
	bool tryStartBirdFlight(const v3f &direction, float vertical_speed,
			float lift_seconds, const v3opos_t *goal = nullptr);
	bool tryStartJump(
			const v3f &direction, std::optional<bool> *start_supported = nullptr);
	float getMovementDropHeight();
	float getPlannedDropHeight();
	bool tryStartDrop(
			const v3f &direction, std::optional<bool> *start_supported = nullptr);
	bool selectWalkDirection(v3f *direction);
	bool followGroundPath(const v3opos_t &target, v3f *direction);
	bool followWaterPath(const v3opos_t &target, v3f *direction);
	void slowForPathCorner(const v3opos_t &position, size_t waypoint_index);
	bool yieldToNearbyMob(v3f *direction);
	void updatePathProgress(float elapsed);
	void moveToward(const v3opos_t &target, bool flee, float speed_factor = 1.0f,
			bool separate = false);
	bool findNodeFood(v3pos_t *food_pos, content_t *food_content);
	ServerActiveObject *findBestFoodItem(
			const v3opos_t &position, bool can_collect_food, float *distance);
	bool luaEntityHasAnyGroup(
			LuaEntitySAO *entity, const std::vector<std::string> &groups) const;
	bool canConsumeNodeTop(const v3pos_t &pos, content_t content);
	bool isValidRatDen(const v3pos_t &position, bool *terrain_known);
	void updateRatDen();
	int countRatDenFood() const;
	void updateRatDenFoodCount();
	bool interactionLineClear(const v3opos_t &target, bool target_is_node);
	void rememberFailedFood(const std::string &guid, const v3opos_t &position);
	void startEating(const std::string &food_name, const std::string &receipt_id = {},
			bool notify_lua = true);
	bool saveFoodEffects();
	bool continueFoodAction(float elapsed);
	bool continueCarriedFood();
	bool dropCarriedFood(const v3opos_t &position, bool force = false);
	void cancelFoodAction(const std::string &reason = "food_interrupted");
	void cancelHunt(bool remember, const char *reason = "cancelled");
	bool isWithinHuntTime() const;
	bool isWithinActivityTime() const;
	void clearRetaliation();
	void rememberAttacker(ServerActiveObject *attacker, float damage);
	float rememberedAttackerSeverity(ServerActiveObject *attacker);
	std::string attackerMemoryIdentity(ServerActiveObject *attacker);
	void rememberHazard(const v3pos_t &position, const std::string &source, float damage);
	void updateAttackerMemories(float elapsed);
	bool updateBrainDecision(bool food_available = false, float food_distance = 0.0f,
			ServerActiveObject *food_candidate = nullptr, bool has_node_food = false,
			v3pos_t node_food_position = {});
	bool updateBrainDecisionV2(bool food_available, float food_distance,
			ServerActiveObject *food_candidate, bool has_node_food,
			v3pos_t node_food_position,
			ServerActiveObject *validated_hunt_target = nullptr,
			bool *hunt_intent_selected = nullptr);
	bool updateBrainDecisionV3(bool food_available, float food_distance,
			ServerActiveObject *food_candidate, bool has_node_food,
			v3pos_t node_food_position,
			ServerActiveObject *validated_hunt_target = nullptr,
			bool *hunt_intent_selected = nullptr);
	std::uint32_t wildlifeTreeEligibleActions(bool has_food, bool current_hazard,
			bool has_regroup_target, std::uint32_t tree_allowed);
	void cancelWorkerJobs();
	void dispatchDeactivate(bool removal);
};
