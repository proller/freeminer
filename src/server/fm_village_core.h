// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "irr_v3d.h"

namespace fm_village_core
{

// Immutable claim data captured after each job's ordered eligibility checks.
// The native leasebook owns process-local leases; Lua retains game and inventory commits.
struct ClaimCandidate
{
	std::size_t source_index = 0;
	double id = 0;
	double priority = 0;
	double base_priority = 0;
	bool available = false;
	bool delivery = false;
	bool preferred_role = false;
	int tree_priority = 0;
	int job_category = 6;
	std::optional<v3opos_t> target;
	std::optional<double> distance;
	std::optional<double> dig_time;
	std::optional<std::size_t> route_index;
};

using RouteCosts = std::map<std::size_t, std::optional<double>>;

// Per-role job-tree ordering is a final deterministic tie-break. Explicit job
// priority, route quality, distance, tool time, and role ownership stay ahead.
int claim_tree_priority(std::string_view role, std::string_view kind);
int claim_category(std::string_view kind);

struct JobDependencyNode
{
	std::int64_t id = 0;
	std::string kind;
	std::string item;
	std::string output;
	std::vector<std::int64_t> prerequisites;
	bool malformed_prerequisites = false;
};

struct JobDependencyRepair
{
	std::vector<std::vector<std::int64_t>> prerequisites;
	std::vector<bool> changed_jobs;
	bool changed = false;
};

struct GoalStepDependency
{
	std::string key;
	std::vector<std::string> prerequisites;
};

// Prepare bounded route probes in queue order, preserving missing target data as
// an invalid input. This does not admit a lease or mutate world state.
std::optional<std::vector<ClaimCandidate>> plan_claims(
		std::vector<ClaimCandidate> candidates, bool route_aware,
		std::size_t max_route_probes);

// Return the one-based original candidate index, including jobs skipped while
// building a route batch. Known-unreachable work cannot starve reachable work,
// while unknown routes retain their normal urgency ordering.
std::optional<std::size_t> select_claim(const std::vector<ClaimCandidate> &candidates,
		const RouteCosts &routes, bool has_cargo, int neural_category = -1);

// Remove invalid prerequisite references and deterministically break cycles.
// The returned edge lists correspond to input order; callers persist them only
// after their surrounding village transaction succeeds.
std::optional<JobDependencyRepair> repair_job_dependencies(
		const std::vector<JobDependencyNode> &jobs);

// Check whether parent -> child can be added without exceeding graph bounds
// or creating a dependency cycle. An existing edge is accepted idempotently.
bool can_link_job_dependency(const std::vector<JobDependencyNode> &jobs,
		std::int64_t parent, std::int64_t child);

// Validate the bounded named-step graph used to turn large village goals into
// runnable jobs. Returns a stable explanation for malformed or cyclic plans.
std::optional<std::string> validate_goal_step_dependencies(
		const std::vector<GoalStepDependency> &steps);

} // namespace fm_village_core
