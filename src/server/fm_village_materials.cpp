// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_planning.h"

#include <algorithm>
#include <map>
#include <queue>
#include <set>

namespace fm_village_planning
{
namespace
{
struct Demand
{
	std::string role;
	std::string key;
	std::string preferred;
	std::vector<std::string> options;
	std::uint32_t required = 0;
};
using Allocation = std::map<std::string, std::map<std::string, std::uint32_t>>;
using Stock = std::map<std::string, std::uint32_t>;
struct Edge
{
	int to;
	int reverse;
	int capacity;
};
struct Capture
{
	int from;
	int edge;
	int to;
};

class Flow
{
public:
	explicit Flow(int nodes) : edges(nodes) {}
	void add(int from, int to, int capacity)
	{
		const int forward = edges[from].size();
		const int backward = edges[to].size();
		edges[from].push_back({to, backward, capacity});
		edges[to].push_back({from, forward, 0});
	}
	int begin_edge(int from) const { return edges[from].size(); }
	int sent(const Capture &capture) const
	{
		const Edge &edge = edges[capture.from][capture.edge];
		return edges[capture.to][edge.reverse].capacity;
	}
	int run(int source, int sink, int limit)
	{
		int total = 0;
		while (total < limit) {
			std::vector<std::pair<int, int>> previous(edges.size(), {-1, -1});
			std::queue<int> pending;
			pending.push(source);
			previous[source] = {source, -1};
			while (!pending.empty() && previous[sink].first < 0) {
				const int from = pending.front();
				pending.pop();
				for (int index = 0; index < static_cast<int>(edges[from].size());
						++index) {
					const Edge &edge = edges[from][index];
					if (edge.capacity > 0 && previous[edge.to].first < 0) {
						previous[edge.to] = {from, index};
						pending.push(edge.to);
					}
				}
			}
			if (previous[sink].first < 0)
				break;
			int amount = limit - total;
			for (int at = sink; at != source;) {
				const auto [from, edge] = previous[at];
				amount = std::min(amount, edges[from][edge].capacity);
				at = from;
			}
			for (int at = sink; at != source;) {
				const auto [from, edge] = previous[at];
				auto &forward = edges[from][edge];
				forward.capacity -= amount;
				edges[at][forward.reverse].capacity += amount;
				at = from;
			}
			total += amount;
		}
		return total;
	}

private:
	std::vector<std::vector<Edge>> edges;
};

std::vector<Demand> demands_from_steps(const std::vector<MaterialStep> &steps)
{
	std::vector<Demand> demands;
	std::map<std::string, int> by_role;
	for (std::size_t i = 0; i < steps.size(); ++i) {
		const auto &step = steps[i];
		const std::string key =
				step.role.empty() ? "\x01step:" + std::to_string(i) : step.role;
		int index;
		const auto found = by_role.find(key);
		if (found == by_role.end()) {
			index = demands.size();
			by_role[key] = index;
			demands.push_back({step.role, key, step.preferred_item, {}, 0});
		} else {
			index = found->second;
		}
		auto &demand = demands[index];
		++demand.required;
		if (demand.options.empty())
			demand.options.push_back(step.preferred_item);
	}
	return demands;
}

bool allocate_demands(std::vector<Demand> demands, Stock stock,
		const std::map<std::string, std::vector<std::string>> &options,
		bool prefer_uniform, Allocation *allocation)
{
	std::vector<int> unsatisfied;
	for (auto &demand : demands) {
		const auto found = options.find(demand.role);
		if (!demand.role.empty() && found != options.end())
			demand.options = found->second;
	}
	if (prefer_uniform) {
		for (int index = 0; index < static_cast<int>(demands.size()); ++index) {
			auto &demand = demands[index];
			const auto preferred = std::find(
					demand.options.begin(), demand.options.end(), demand.preferred);
			if (preferred != demand.options.end())
				std::iter_swap(demand.options.begin(), preferred);
			for (const auto &item : demand.options) {
				if (stock[item] < demand.required)
					continue;
				stock[item] -= demand.required;
				(*allocation)[demand.key][item] += demand.required;
				demand.required = 0;
				break;
			}
		}
	}
	std::set<std::string> names;
	for (const auto &[item, count] : stock)
		names.insert(item);
	for (int index = 0; index < static_cast<int>(demands.size()); ++index) {
		auto &demand = demands[index];
		if (!demand.required)
			continue;
		const auto found = options.find(demand.role);
		if (!demand.role.empty() && found != options.end())
			demand.options = found->second;
		std::set<std::string> seen;
		demand.options.erase(std::remove_if(demand.options.begin(), demand.options.end(),
									 [&](const std::string &item) {
										 if (item.empty() || item.size() > 128 ||
												 !seen.insert(item).second)
											 return true;
										 names.insert(item);
										 return false;
									 }),
				demand.options.end());
		if (demand.options.empty())
			return false;
		unsatisfied.push_back(index);
	}
	int required = 0;
	for (const auto &demand : demands)
		required += demand.required;
	if (!required)
		return true;
	const int source = 0, demand_base = 1, item_base = demand_base + demands.size();
	const int sink = item_base + names.size();
	Flow flow(sink + 1);
	std::vector<std::string> items(names.begin(), names.end());
	std::map<std::string, int> indices;
	for (int index = 0; index < static_cast<int>(items.size()); ++index)
		indices[items[index]] = index;
	for (const auto &item : items)
		flow.add(item_base + indices[item], sink,
				std::min<std::uint32_t>(stock[item], 64));
	std::map<std::pair<int, int>, Capture> captures;
	for (const int index : unsatisfied) {
		const auto &demand = demands[index];
		const int node = demand_base + index;
		flow.add(source, node, demand.required);
		for (const auto &item : demand.options) {
			const int at = flow.begin_edge(node), to = item_base + indices[item];
			flow.add(node, to, demand.required);
			captures[{index, indices[item]}] = {node, at, to};
		}
	}
	if (flow.run(source, sink, required) != required)
		return false;
	for (const auto &[location, capture] : captures) {
		const int amount = flow.sent(capture);
		if (amount)
			(*allocation)[demands[location.first].key][items[location.second]] += amount;
	}
	return true;
}

} // namespace

MaterialPlan select_materials(const std::vector<MaterialStep> &steps,
		const std::map<std::string, std::vector<std::string>> &options,
		const std::map<std::string, std::uint32_t> &stock)
{
	MaterialPlan result;
	if (steps.empty() || steps.size() > 64) {
		result.blocker = "material plan must contain 1 to 64 steps";
		return result;
	}
	for (const auto &step : steps)
		if (step.preferred_item.empty() || step.preferred_item.size() > 128 ||
				step.role.size() > 64) {
			result.blocker = "invalid material step";
			return result;
		}
	Allocation allocation;
	bool complete = allocate_demands(
			demands_from_steps(steps), stock, options, true, &allocation);
	if (!complete) {
		allocation.clear();
		complete = allocate_demands(
				demands_from_steps(steps), stock, options, false, &allocation);
	}
	if (!complete) {
		result.blocker = "insufficient stock for requested material roles";
		return result;
	}
	std::map<std::string, std::map<std::string, std::uint32_t>> used;
	for (std::size_t index = 0; index < steps.size(); ++index) {
		const auto &step = steps[index];
		const std::string key =
				step.role.empty() ? "\x01step:" + std::to_string(index) : step.role;
		auto &chosen = allocation[key];
		auto &consumed = used[key];
		std::string item;
		if (chosen[step.preferred_item] > consumed[step.preferred_item]) {
			item = step.preferred_item;
		} else {
			for (const auto &[candidate, count] : chosen)
				if (consumed[candidate] < count) {
					item = candidate;
					break;
				}
		}
		if (item.empty()) {
			result.blocker = "material allocation cannot map every placement";
			return result;
		}
		++consumed[item];
		result.items.push_back(item);
		++result.bill[item];
	}
	result.complete = result.items.size() == steps.size();
	return result;
}

} // namespace fm_village_planning
