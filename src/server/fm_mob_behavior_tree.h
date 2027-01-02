// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "server/fm_mob_brain.h"
#include "server/fm_behavior_tree.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>

namespace fm_mob_behavior_tree
{
// The neural selector proposes one of these action leaves. The caller builds
// the condition mask from current world state and rechecks it before ticking.
// Action implementations return true when running or completed, and false
// when they fail so that the enclosing rule-based behavior can take over.
struct ActionNode
{
	fm_mob_brain::Goal goal;
};

enum class WildlifeTree : std::uint8_t
{
	Rat,
	HerdGrazer,
	Bird,
	PredatoryBird,
	Predator,
	HomeBound,
	Wanderer,
	Aquatic,
	AquaticPredator,
	Amphibious,
	Humanoid,
	Generic
};

constexpr std::string_view wildlife_profile_name(WildlifeTree tree)
{
	switch (tree) {
	case WildlifeTree::Rat:
		return "rat";
	case WildlifeTree::HerdGrazer:
		return "cow";
	case WildlifeTree::Bird:
		return "bird";
	case WildlifeTree::PredatoryBird:
		return "predatory_bird";
	case WildlifeTree::Predator:
		return "predator";
	case WildlifeTree::HomeBound:
		return "homebound";
	case WildlifeTree::Wanderer:
		return "wander";
	case WildlifeTree::Aquatic:
		return "aquatic";
	case WildlifeTree::AquaticPredator:
		return "aquatic_predator";
	case WildlifeTree::Amphibious:
		return "amphibious";
	case WildlifeTree::Humanoid:
		return "npc";
	case WildlifeTree::Generic:
		return "generic";
	}
	return "generic";
}

constexpr float hunt_priority_bias(WildlifeTree tree)
{
	switch (tree) {
	case WildlifeTree::Predator:
	case WildlifeTree::AquaticPredator:
	case WildlifeTree::Amphibious:
		return 0.12f;
	case WildlifeTree::PredatoryBird:
		return 0.08f;
	default:
		return 0.0f;
	}
}
static_assert(hunt_priority_bias(WildlifeTree::Predator) >
			  hunt_priority_bias(WildlifeTree::PredatoryBird));
static_assert(hunt_priority_bias(WildlifeTree::Amphibious) ==
			  hunt_priority_bias(WildlifeTree::Predator));
static_assert(hunt_priority_bias(WildlifeTree::PredatoryBird) >
			  hunt_priority_bias(WildlifeTree::HerdGrazer));

struct TreeDefinition
{
	WildlifeTree kind;
	std::array<ActionNode, fm_mob_brain::OUTPUTS> leaves;
	std::uint32_t allowed;
	// FMB2's Hunt output is a separate action ID. Keep FMB1's six output IDs
	// unchanged while recording whether this profile has the native hunt tree.
	bool allows_hunt = false;
	// FMB3 Follow is an optional leaf enabled only for definitions with a
	// configured follow relationship. Keep that capability on the resolved tree
	// so the output cannot bypass profile resolution.
	bool allows_follow = false;
};

inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> wildlife_actions{{
		{fm_mob_brain::Goal::Idle},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Regroup},
}};

inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> rat_tree_leaves{{
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Idle},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> grazer_tree_leaves{{
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Idle},
		{fm_mob_brain::Goal::ReturnHome},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> bird_tree_leaves{{
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Idle},
		{fm_mob_brain::Goal::ReturnHome},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> aquatic_tree_leaves{{
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Idle},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::SeekShelter},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> predator_tree_leaves{{
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Idle},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> predatory_bird_tree_leaves{
		{
				{fm_mob_brain::Goal::Forage},
				{fm_mob_brain::Goal::Regroup},
				{fm_mob_brain::Goal::SeekShelter},
				{fm_mob_brain::Goal::Wander},
				{fm_mob_brain::Goal::Idle},
				{fm_mob_brain::Goal::ReturnHome},
		}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS>
		aquatic_predator_tree_leaves{{
				{fm_mob_brain::Goal::Forage},
				{fm_mob_brain::Goal::Regroup},
				{fm_mob_brain::Goal::Wander},
				{fm_mob_brain::Goal::ReturnHome},
				{fm_mob_brain::Goal::Idle},
				{fm_mob_brain::Goal::SeekShelter},
		}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> amphibious_tree_leaves{{
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::Idle},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> homebound_tree_leaves{{
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Idle},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> humanoid_tree_leaves{{
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Idle},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::SeekShelter},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> generic_tree_leaves{{
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Idle},
		{fm_mob_brain::Goal::ReturnHome},
}};
inline constexpr std::array<ActionNode, fm_mob_brain::OUTPUTS> wanderer_tree_leaves{{
		{fm_mob_brain::Goal::Wander},
		{fm_mob_brain::Goal::Forage},
		{fm_mob_brain::Goal::SeekShelter},
		{fm_mob_brain::Goal::Regroup},
		{fm_mob_brain::Goal::ReturnHome},
		{fm_mob_brain::Goal::Idle},
}};

constexpr std::uint32_t goal_bit(fm_mob_brain::Goal goal)
{
	return 1u << static_cast<unsigned int>(goal);
}

constexpr bool valid_tree(const TreeDefinition &tree)
{
	std::uint32_t leaves = 0;
	for (const ActionNode &node : tree.leaves) {
		const auto bit = goal_bit(node.goal);
		if (leaves & bit)
			return false;
		leaves |= bit;
	}
	return (tree.allowed & ~leaves) == 0;
}

template <typename... Nodes>
bool tick_priority_selector(Nodes &&...nodes)
{
	return (std::invoke(std::forward<Nodes>(nodes)) || ...);
}

// These profiles constrain the shared model to actions appropriate for the
// actor's existing movement and behavior implementation. World-state checks
// further narrow the mask at submission and again before committing an action.
constexpr std::uint32_t wildlife_profile(
		std::string_view behavior, bool swims, bool has_home = false)
{
	using fm_mob_brain::Goal;
	const auto common =
			goal_bit(Goal::Idle) | goal_bit(Goal::Wander) | goal_bit(Goal::Forage);
	if (behavior == "rat")
		return common | goal_bit(Goal::ReturnHome) | goal_bit(Goal::SeekShelter) |
			   goal_bit(Goal::Regroup);
	if (behavior == "npc")
		return goal_bit(Goal::Idle) | goal_bit(Goal::Wander) | goal_bit(Goal::Regroup) |
			   (has_home ? goal_bit(Goal::ReturnHome) : 0u);
	if (swims)
		return common | goal_bit(Goal::Regroup) |
			   (has_home ? goal_bit(Goal::ReturnHome) : 0u);
	if (behavior == "cow")
		return common | goal_bit(Goal::SeekShelter) | goal_bit(Goal::Regroup) |
			   (has_home ? goal_bit(Goal::ReturnHome) : 0u);
	if (behavior == "bird")
		return common | goal_bit(Goal::SeekShelter) | goal_bit(Goal::Regroup) |
			   (has_home ? goal_bit(Goal::ReturnHome) : 0u);
	if (behavior == "wander")
		return common | goal_bit(Goal::SeekShelter) | goal_bit(Goal::Regroup) |
			   (has_home ? goal_bit(Goal::ReturnHome) : 0u);
	return common | goal_bit(Goal::Regroup) | (swims ? 0u : goal_bit(Goal::SeekShelter)) |
		   (has_home ? goal_bit(Goal::ReturnHome) : 0u);
}

// Every supported behavior is bound to an explicit tree identity. The leaf
// vocabulary is shared, while each tree exposes only actions implemented for
// that species and movement mode. This keeps model outputs portable without
// pretending all species have the same behavior graph.
constexpr TreeDefinition wildlife_tree(std::string_view behavior, bool swims,
		bool has_home, bool hunts, bool amphibious = false, bool follows = false)
{
	using fm_mob_brain::Goal;
	if (behavior == "rat")
		return {WildlifeTree::Rat, rat_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	if (behavior == "npc")
		return {WildlifeTree::Humanoid, humanoid_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	if (amphibious) {
		const auto amphibious_allowed = goal_bit(Goal::Idle) | goal_bit(Goal::Wander) |
										goal_bit(Goal::Forage) | goal_bit(Goal::Regroup) |
										goal_bit(Goal::SeekShelter) |
										(has_home ? goal_bit(Goal::ReturnHome) : 0u);
		return {WildlifeTree::Amphibious, amphibious_tree_leaves, amphibious_allowed,
				hunts, follows};
	}
	if (swims && hunts)
		return {WildlifeTree::AquaticPredator, aquatic_predator_tree_leaves,
				wildlife_profile(behavior, swims, has_home), true, follows};
	if (swims)
		return {WildlifeTree::Aquatic, aquatic_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	if (behavior == "cow")
		return {WildlifeTree::HerdGrazer, grazer_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	if (behavior == "bird" && hunts) {
		return {WildlifeTree::PredatoryBird, predatory_bird_tree_leaves,
				wildlife_profile(behavior, swims, has_home), true, follows};
	}
	if (behavior == "bird")
		return {WildlifeTree::Bird, bird_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	if (hunts)
		return {WildlifeTree::Predator, predator_tree_leaves,
				wildlife_profile(behavior, swims, has_home), true, follows};
	if (has_home)
		return {WildlifeTree::HomeBound, homebound_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	if (behavior == "wander")
		return {WildlifeTree::Wanderer, wanderer_tree_leaves,
				wildlife_profile(behavior, swims, has_home), hunts, follows};
	// Every native mob now has a distinct C++ tree instance, even when its
	// species profile has no extra optional leaves yet. Definition-specific
	// restrictions are applied by the movement and eligibility masks.
	const auto generic_allowed =
			goal_bit(fm_mob_brain::Goal::Idle) | goal_bit(fm_mob_brain::Goal::Wander) |
			goal_bit(fm_mob_brain::Goal::Forage) | goal_bit(fm_mob_brain::Goal::Regroup) |
			(swims ? 0u : goal_bit(fm_mob_brain::Goal::SeekShelter)) |
			(has_home ? goal_bit(fm_mob_brain::Goal::ReturnHome) : 0u);
	return {WildlifeTree::Generic, generic_tree_leaves, generic_allowed, hunts, follows};
}

static_assert(valid_tree(
		{WildlifeTree::Rat, rat_tree_leaves, wildlife_profile("rat", false, true)}));
static_assert(valid_tree({WildlifeTree::HerdGrazer, grazer_tree_leaves,
		wildlife_profile("cow", false, true)}));
static_assert(valid_tree(
		{WildlifeTree::Bird, bird_tree_leaves, wildlife_profile("bird", false, false)}));
static_assert((wildlife_profile("bird", false, false) &
					  goal_bit(fm_mob_brain::Goal::SeekShelter)) != 0);
static_assert(valid_tree(wildlife_tree("bird", false, true, true)));
static_assert(valid_tree(wildlife_tree("predator", true, false, true)));
static_assert(valid_tree(wildlife_tree("predator", false, true, true)));
static_assert(wildlife_tree("predator", false, true, true).allows_hunt);
static_assert(!wildlife_tree("cow", false, true, false).allows_hunt);
static_assert(wildlife_tree("cow", false, true, false, false, true).allows_follow);
static_assert(!wildlife_tree("cow", false, true, false).allows_follow);
static_assert(valid_tree({WildlifeTree::Predator, predator_tree_leaves,
		wildlife_profile("predator", false, true)}));
static_assert(valid_tree({WildlifeTree::HomeBound, homebound_tree_leaves,
		wildlife_profile("generic", false, true)}));
static_assert(valid_tree({WildlifeTree::Wanderer, wanderer_tree_leaves,
		wildlife_profile("wander", false, false)}));
static_assert(valid_tree({WildlifeTree::Aquatic, aquatic_tree_leaves,
		wildlife_profile("generic", true, false)}));
static_assert(valid_tree(wildlife_tree("wander", false, true, true, true)));
static_assert(valid_tree(wildlife_tree("predator", true, false, true)));
static_assert(valid_tree({WildlifeTree::Humanoid, humanoid_tree_leaves,
		wildlife_profile("npc", false, true)}));
static_assert(valid_tree(wildlife_tree("generic", false, true, false)));
static_assert(wildlife_tree("rat", false, false, false).kind == WildlifeTree::Rat);
static_assert(wildlife_tree("npc", false, false, false).kind == WildlifeTree::Humanoid);
static_assert(wildlife_tree("cow", false, false, false).kind == WildlifeTree::HerdGrazer);
static_assert(wildlife_tree("bird", false, false, false).kind == WildlifeTree::Bird);
static_assert(
		wildlife_tree("bird", false, false, true).kind == WildlifeTree::PredatoryBird);
static_assert(
		wildlife_tree("wander", false, false, false).kind == WildlifeTree::Wanderer);
static_assert(
		wildlife_tree("wander", false, true, false).kind == WildlifeTree::HomeBound);
static_assert(wildlife_tree("wander", true, false, false).kind == WildlifeTree::Aquatic);
static_assert(
		wildlife_tree("wander", true, false, true).kind == WildlifeTree::AquaticPredator);
static_assert(wildlife_tree("wander", true, false, true, true).kind ==
			  WildlifeTree::Amphibious);
static_assert(wildlife_tree("wander", false, false, true).kind == WildlifeTree::Predator);
static_assert(
		wildlife_tree("unrecognized", false, false, false).kind == WildlifeTree::Generic);
static_assert(bird_tree_leaves[0].goal == fm_mob_brain::Goal::Regroup);
static_assert(predatory_bird_tree_leaves[0].goal == fm_mob_brain::Goal::Forage);
static_assert(predator_tree_leaves[0].goal == fm_mob_brain::Goal::Forage);
static_assert(aquatic_predator_tree_leaves[2].goal == fm_mob_brain::Goal::Wander);

inline std::optional<fm_mob_brain::Goal> resolve_neural_leaf(
		const TreeDefinition &tree, int selected, std::uint32_t eligible)
{
	for (const ActionNode &node : tree.leaves) {
		const auto index = static_cast<unsigned int>(node.goal);
		if (selected == static_cast<int>(index) &&
				(tree.allowed & eligible & (1u << index)))
			return node.goal;
	}
	return std::nullopt;
}

template <typename Execute>
bool tick_neural_selector(const TreeDefinition &tree, int selected,
		std::uint32_t eligible, Execute &&execute)
{
	return fm_behavior_tree::tick_selector(
			tree.leaves,
			[&](const ActionNode &node) {
				const auto index = static_cast<unsigned int>(node.goal);
				return selected == static_cast<int>(index) &&
					   (tree.allowed & eligible & (1u << index));
			},
			[&](const ActionNode &node) { return execute(node.goal); });
}

// FMB2 adds Hunt at output ID 6 without changing the FMB1 tree vocabulary.
// The selected intent still passes through this profile-specific selector;
// the caller's Hunt leaf then hands off to the existing validated target and
// attack lifecycle in the normal server-thread decision path.
template <typename Execute>
bool tick_neural_selector_v2(const TreeDefinition &tree, int selected,
		std::uint32_t eligible, Execute &&execute)
{
	if (selected == static_cast<int>(fm_mob_brain::GoalV2::Hunt)) {
		const auto hunt_bit = 1u << static_cast<unsigned int>(fm_mob_brain::GoalV2::Hunt);
		return tree.allows_hunt && (eligible & hunt_bit) &&
			   execute(fm_mob_brain::GoalV2::Hunt);
	}
	if (selected < 0 || selected >= static_cast<int>(fm_mob_brain::OUTPUTS))
		return false;
	return tick_neural_selector(tree, selected, eligible, [&](fm_mob_brain::Goal goal) {
		return execute(static_cast<fm_mob_brain::GoalV2>(goal));
	});
}

template <typename Execute>
bool tick_neural_selector_v3(const TreeDefinition &tree, int selected,
		std::uint32_t eligible, Execute &&execute)
{
	if (selected == static_cast<int>(fm_mob_brain::GoalV3::Follow)) {
		const auto follow_bit =
				1u << static_cast<unsigned int>(fm_mob_brain::GoalV3::Follow);
		return tree.allows_follow && (eligible & follow_bit) &&
			   execute(fm_mob_brain::GoalV3::Follow);
	}
	return tick_neural_selector_v2(
			tree, selected, eligible, [&](fm_mob_brain::GoalV2 goal) {
				return execute(static_cast<fm_mob_brain::GoalV3>(goal));
			});
}

template <typename Execute>
bool tick_neural_selector(int selected, std::uint32_t eligible, Execute &&execute)
{
	const TreeDefinition common{WildlifeTree::Generic, wildlife_actions, eligible};
	return tick_neural_selector(common, selected, eligible, execute);
}

// Keep the neural schema shared while letting each tree express a small
// preference for its earlier leaves. The total spread is at most 5% of the
// fixed-point score range, so current world-state utilities remain dominant.
constexpr std::int16_t neural_priority_bias(
		const TreeDefinition &tree, fm_mob_brain::Goal goal)
{
	for (std::size_t i = 0; i < tree.leaves.size(); ++i) {
		if (tree.leaves[i].goal == goal)
			return static_cast<std::int16_t>(
					(tree.leaves.size() - i - 1) * (fm_mob_brain::SCALE / 100));
	}
	return 0;
}

template <typename Execute>
bool tick_fallback_selector(
		const TreeDefinition &tree, std::uint32_t eligible, Execute &&execute)
{
	return fm_behavior_tree::tick_selector(
			tree.leaves,
			[&](const ActionNode &node) {
				return (tree.allowed & eligible & goal_bit(node.goal)) != 0;
			},
			[&](const ActionNode &node) { return execute(node.goal); });
}
} // namespace fm_mob_behavior_tree
