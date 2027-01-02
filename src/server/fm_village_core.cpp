// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_core.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace fm_village_core
{
int claim_tree_priority(std::string_view role, std::string_view kind)
{
	static constexpr std::string_view farmer[] = {"plant_crop", "plant_wheat",
			"prepare_soil", "fetch_crop_seed", "fetch_wheat_seed", "replant", "cook",
			"gather", "deliver", "return_fuel", "process", "build", "path_repair_fill",
			"clear_water", "fetch_tool", "visit"};
	static constexpr std::string_view lumberjack[] = {"gather", "process", "deliver",
			"build", "path_repair_fill", "clear_water", "fetch_tool", "cook",
			"plant_crop", "plant_wheat", "prepare_soil", "fetch_crop_seed",
			"fetch_wheat_seed", "replant", "return_fuel", "visit"};
	static constexpr std::string_view guard[] = {"visit", "clear_water",
			"path_repair_fill", "deliver", "gather", "build", "fetch_tool", "process",
			"cook", "return_fuel", "plant_crop", "plant_wheat", "prepare_soil",
			"fetch_crop_seed", "fetch_wheat_seed", "replant"};
	static constexpr std::string_view builder[] = {"build", "path_repair_fill", "gather",
			"fetch_tool", "deliver", "clear_water", "process", "return_fuel", "cook",
			"visit", "plant_crop", "plant_wheat", "prepare_soil", "fetch_crop_seed",
			"fetch_wheat_seed", "replant"};
	static constexpr std::string_view miner[] = {"gather", "clear_water", "deliver",
			"path_repair_fill", "fetch_tool", "build", "process", "return_fuel", "visit",
			"cook", "plant_crop", "plant_wheat", "prepare_soil", "fetch_crop_seed",
			"fetch_wheat_seed", "replant"};
	static constexpr std::string_view gatherer[] = {"gather", "deliver", "visit",
			"clear_water", "path_repair_fill", "build", "fetch_tool", "cook", "process",
			"return_fuel", "plant_crop", "plant_wheat", "prepare_soil", "fetch_crop_seed",
			"fetch_wheat_seed", "replant"};
	static constexpr std::string_view generic[] = {"deliver", "gather", "build", "visit",
			"clear_water", "path_repair_fill", "fetch_tool", "process", "cook",
			"return_fuel", "plant_crop", "plant_wheat", "prepare_soil", "fetch_crop_seed",
			"fetch_wheat_seed", "replant"};
	const auto rank = [kind](const auto &order) {
		for (std::size_t i = 0; i < std::size(order); ++i) {
			if (order[i] == kind)
				return static_cast<int>(i);
		}
		return static_cast<int>(std::size(order));
	};
	if (role == "farmer")
		return rank(farmer);
	if (role == "lumberjack")
		return rank(lumberjack);
	if (role == "guard")
		return rank(guard);
	if (role == "builder")
		return rank(builder);
	if (role == "miner")
		return rank(miner);
	if (role == "gatherer")
		return rank(gatherer);
	return rank(generic);
}

int claim_category(std::string_view kind)
{
	if (kind == "plant_crop" || kind == "plant_wheat" || kind == "prepare_soil" ||
			kind == "fetch_crop_seed" || kind == "fetch_wheat_seed" || kind == "replant")
		return 0;
	if (kind == "build" || kind == "path_repair_fill")
		return 1;
	if (kind == "gather" || kind == "clear_water")
		return 2;
	if (kind == "process" || kind == "cook" || kind == "return_fuel" ||
			kind == "fetch_tool")
		return 3;
	if (kind == "deliver")
		return 4;
	if (kind == "visit")
		return 5;
	return 6;
}

namespace
{
std::optional<double> route_cost(
		const ClaimCandidate &candidate, const RouteCosts &routes)
{
	if (!candidate.route_index || *candidate.route_index < 1 ||
			*candidate.route_index > 4)
		return std::nullopt;
	const auto entry = routes.find(*candidate.route_index);
	return entry == routes.end() ? std::nullopt : entry->second;
}

bool valid_route(const std::optional<double> &cost)
{
	return cost && std::isfinite(*cost) && *cost >= 0 && *cost <= 4096 &&
		   std::floor(*cost) == *cost;
}
} // namespace

std::optional<std::vector<ClaimCandidate>> plan_claims(
		std::vector<ClaimCandidate> candidates, bool route_aware,
		std::size_t max_route_probes)
{
	max_route_probes = std::min<std::size_t>(4, max_route_probes);
	std::size_t probes = 0;
	for (auto &candidate : candidates) {
		candidate.route_index.reset();
		if (!candidate.available)
			continue;
		if (candidate.target) {
			for (double coordinate :
					{candidate.target->X, candidate.target->Y, candidate.target->Z})
				if (!std::isfinite(coordinate))
					return std::nullopt;
		}
		if (candidate.distance && !std::isfinite(*candidate.distance))
			return std::nullopt;
		if (candidate.dig_time &&
				(!std::isfinite(*candidate.dig_time) || *candidate.dig_time < 0))
			candidate.dig_time.reset();
		if (!std::isfinite(candidate.id) || !std::isfinite(candidate.priority) ||
				!std::isfinite(candidate.base_priority))
			return std::nullopt;
		if (!route_aware || !candidate.distance || *candidate.distance > 32 * 32 ||
				probes >= max_route_probes)
			continue;
		candidate.route_index = ++probes;
	}
	return candidates;
}

std::optional<std::size_t> select_claim(const std::vector<ClaimCandidate> &candidates,
		const RouteCosts &routes, bool has_cargo, int neural_category)
{
	bool has_reachable = false;
	bool cargo_has_work = false;
	for (const auto &candidate : candidates) {
		if (!candidate.available)
			continue;
		has_reachable = has_reachable || valid_route(route_cost(candidate, routes));
		cargo_has_work = cargo_has_work || !candidate.delivery;
	}

	const ClaimCandidate *best = nullptr;
	bool best_reachable = false;
	std::optional<double> best_route;
	std::size_t best_tier = 0;
	for (const auto &candidate : candidates) {
		if (!candidate.available || !std::isfinite(candidate.id) ||
				!std::isfinite(candidate.priority) ||
				!std::isfinite(candidate.base_priority))
			continue;
		const auto raw_route = route_cost(candidate, routes);
		const bool known_reachable = valid_route(raw_route);
		// Lua's previous comparator treated unknown and unreachable routes as
		// equal after applying the separate unreachable-route tier.
		const auto route = known_reachable ? raw_route : std::nullopt;
		const bool route_better = known_reachable && best_reachable &&
								  (!best_route || *route < *best_route);
		const std::size_t tier = has_reachable && raw_route && *raw_route == -1 ? 2 : 0;
		const double priority =
				has_cargo && candidate.delivery && !cargo_has_work
						? std::max(candidate.priority, candidate.base_priority + 50)
						: candidate.priority;
		const double best_priority =
				best && has_cargo && best->delivery && !cargo_has_work
						? std::max(best->priority, best->base_priority + 50)
						: (best ? best->priority : 0);
		const bool tier_better = !best || tier < best_tier;
		bool better = tier_better;
		if (best && tier == best_tier) {
			if (priority != best_priority)
				better = priority > best_priority;
			else if (known_reachable && !best_reachable)
				better = true;
			else if (known_reachable == best_reachable) {
				if (route != best_route)
					better = route_better;
				else if (neural_category >= 0 &&
						 (candidate.job_category == neural_category) !=
								 (best->job_category == neural_category))
					better = candidate.job_category == neural_category;
				else if (candidate.distance != best->distance)
					better = candidate.distance && best->distance &&
							 *candidate.distance < *best->distance;
				else if (candidate.dig_time != best->dig_time)
					better = candidate.dig_time && best->dig_time &&
							 *candidate.dig_time < *best->dig_time;
				else if (candidate.preferred_role != best->preferred_role)
					better = candidate.preferred_role;
				else if (candidate.tree_priority != best->tree_priority)
					better = candidate.tree_priority < best->tree_priority;
				else
					better = candidate.id < best->id;
			}
		}
		if (better) {
			best = &candidate;
			best_reachable = known_reachable;
			best_route = route;
			best_tier = tier;
		}
	}
	return best ? std::optional<std::size_t>(best->source_index + 1) : std::nullopt;
}

std::optional<JobDependencyRepair> repair_job_dependencies(
		const std::vector<JobDependencyNode> &jobs)
{
	if (jobs.size() > 512)
		return std::nullopt;
	std::unordered_map<std::int64_t, std::size_t> by_id;
	by_id.reserve(jobs.size());
	for (std::size_t i = 0; i < jobs.size(); ++i) {
		if (jobs[i].id <= 0 || !by_id.emplace(jobs[i].id, i).second)
			return std::nullopt;
	}

	std::vector<unsigned char> state(jobs.size(), 0);
	std::unordered_set<std::uint64_t> cyclic_edges;
	const auto edge_key = [](std::size_t parent, std::size_t child) {
		return (static_cast<std::uint64_t>(parent) << 32) |
			   static_cast<std::uint64_t>(child);
	};
	const auto visit = [&](auto &&self, std::size_t parent) -> void {
		state[parent] = 1;
		for (const std::int64_t prerequisite : jobs[parent].prerequisites) {
			const auto found = by_id.find(prerequisite);
			if (found == by_id.end())
				continue;
			const std::size_t child = found->second;
			if (state[child] == 1) {
				cyclic_edges.insert(edge_key(parent, child));
			} else if (state[child] == 0) {
				self(self, child);
			}
		}
		state[parent] = 2;
	};
	for (std::size_t i = 0; i < jobs.size(); ++i)
		if (state[i] == 0)
			visit(visit, i);

	const auto item_name = [](const std::string &value) -> std::string_view {
		const auto word = [](unsigned char ch) {
			return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
				   (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
		};
		std::size_t index = 0;
		while (index < value.size() && word(static_cast<unsigned char>(value[index])))
			++index;
		if (index == 0 || index >= value.size() || value[index] != ':')
			return {};
		++index;
		const std::size_t item_start = index;
		while (index < value.size() && word(static_cast<unsigned char>(value[index])))
			++index;
		if (index == item_start)
			return {};
		return std::string_view(value).substr(0, index);
	};
	JobDependencyRepair result;
	result.prerequisites.resize(jobs.size());
	result.changed_jobs.resize(jobs.size(), false);
	for (std::size_t parent = 0; parent < jobs.size(); ++parent) {
		const auto &job = jobs[parent];
		auto &clean = result.prerequisites[parent];
		std::unordered_set<std::int64_t> seen;
		bool changed = job.malformed_prerequisites;
		for (const std::int64_t prerequisite : job.prerequisites) {
			const auto found = by_id.find(prerequisite);
			if (found == by_id.end() || prerequisite == job.id ||
					!seen.insert(prerequisite).second ||
					cyclic_edges.count(edge_key(parent, found->second))) {
				changed = true;
				continue;
			}
			const JobDependencyNode &child = jobs[found->second];
			const std::string_view required = item_name(job.item);
			const std::string_view produced = item_name(child.output);
			if (job.kind == "build" && child.kind == "process" && required.size() > 0 &&
					produced.size() > 0 && required != produced) {
				changed = true;
				continue;
			}
			clean.push_back(prerequisite);
		}
		if (clean.size() != job.prerequisites.size())
			changed = true;
		result.changed_jobs[parent] = changed;
		result.changed = result.changed || changed;
	}
	return result;
}

bool can_link_job_dependency(const std::vector<JobDependencyNode> &jobs,
		std::int64_t parent, std::int64_t child)
{
	if (jobs.size() > 512 || parent <= 0 || child <= 0 || parent == child)
		return false;
	const auto repaired = repair_job_dependencies(jobs);
	if (!repaired || repaired->changed)
		return false;
	std::unordered_map<std::int64_t, std::size_t> by_id;
	by_id.reserve(jobs.size());
	for (std::size_t i = 0; i < jobs.size(); ++i) {
		if (jobs[i].id <= 0 || !by_id.emplace(jobs[i].id, i).second ||
				jobs[i].malformed_prerequisites || jobs[i].prerequisites.size() > 16)
			return false;
	}
	const auto parent_it = by_id.find(parent);
	const auto child_it = by_id.find(child);
	if (parent_it == by_id.end() || child_it == by_id.end())
		return false;
	for (const auto &job : jobs) {
		std::unordered_set<std::int64_t> unique;
		for (const std::int64_t dependency : job.prerequisites) {
			if (by_id.find(dependency) == by_id.end() || dependency == job.id ||
					!unique.insert(dependency).second)
				return false;
		}
	}
	const auto &dependencies = jobs[parent_it->second].prerequisites;
	if (std::find(dependencies.begin(), dependencies.end(), child) != dependencies.end())
		return true;
	if (dependencies.size() >= 16)
		return false;

	std::vector<unsigned char> seen(jobs.size(), 0);
	std::vector<std::size_t> pending{child_it->second};
	while (!pending.empty()) {
		const std::size_t index = pending.back();
		pending.pop_back();
		if (index == parent_it->second)
			return false;
		if (seen[index])
			continue;
		seen[index] = 1;
		for (const std::int64_t dependency : jobs[index].prerequisites) {
			const auto found = by_id.find(dependency);
			pending.push_back(found->second);
		}
	}
	return true;
}

std::optional<std::string> validate_goal_step_dependencies(
		const std::vector<GoalStepDependency> &steps)
{
	constexpr std::size_t MAX_STEPS = 256;
	constexpr std::size_t MAX_DEPENDENCIES = 16;
	const auto valid_key = [](std::string_view key, std::size_t maximum) {
		if (key.empty() || key.size() > maximum)
			return false;
		return std::all_of(key.begin(), key.end(), [](unsigned char ch) {
			return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
				   (ch >= '0' && ch <= '9') || ch == '_' || ch == ':' || ch == '/' ||
				   ch == '-' || ch == '.';
		});
	};
	if (steps.size() > MAX_STEPS)
		return "goal plan exceeds 256 steps";
	std::unordered_map<std::string, std::size_t> by_key;
	by_key.reserve(steps.size());
	for (std::size_t i = 0; i < steps.size(); ++i) {
		if (!valid_key(steps[i].key, 96) || !by_key.emplace(steps[i].key, i).second)
			return "invalid or duplicate goal step key";
		if (steps[i].prerequisites.size() > MAX_DEPENDENCIES)
			return "goal step has more than 16 prerequisites";
	}
	std::vector<std::vector<std::size_t>> edges(steps.size());
	for (std::size_t i = 0; i < steps.size(); ++i) {
		std::unordered_set<std::string> seen;
		for (const auto &dependency : steps[i].prerequisites) {
			const auto found = by_key.find(dependency);
			if (!valid_key(dependency, 96) || found == by_key.end() ||
					found->second == i || !seen.insert(dependency).second)
				return "invalid goal prerequisite";
			edges[i].push_back(found->second);
		}
	}
	std::vector<unsigned char> state(steps.size(), 0);
	const auto visit = [&](auto &&self, std::size_t index) -> bool {
		if (state[index] == 1)
			return false;
		if (state[index] == 2)
			return true;
		state[index] = 1;
		for (const auto dependency : edges[index])
			if (!self(self, dependency))
				return false;
		state[index] = 2;
		return true;
	};
	for (std::size_t i = 0; i < steps.size(); ++i)
		if (!visit(visit, i))
			return "goal dependency cycle";
	return std::nullopt;
}

} // namespace fm_village_core
