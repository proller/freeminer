#pragma once

#include "arnis_types.h"
#include "arnis-cpp/src/bresenham.h"
#include "arnis-cpp/src/element_processing/way_segments.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <set>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace arnis
{
namespace model_footprint
{
using Point = std::pair<double, double>;
using Ring = std::vector<Point>;
using Spans = std::vector<std::pair<double, double>>;

struct Bounds
{
	int min_x = 0, min_z = 0, max_x = 0, max_z = 0;
	bool contains(int x, int z) const
	{
		return x >= min_x && x <= max_x && z >= min_z && z <= max_z;
	}
};

inline std::optional<std::array<int, 4>> whole_bounds(const tags_t &tags)
{
	const auto found = tags.find("arnis:model_footprint");
	if (found == tags.end())
		return std::nullopt;
	std::array<int, 6> values{};
	std::string_view raw = found->second;
	for (std::size_t i = 0; i < values.size(); ++i) {
		while (!raw.empty() && raw.front() == ' ')
			raw.remove_prefix(1);
		const auto end = raw.find(' ');
		const auto token = raw.substr(0, end);
		const auto [ptr, error] =
				std::from_chars(token.data(), token.data() + token.size(), values[i]);
		if (token.empty() || error != std::errc{} || ptr != token.data() + token.size())
			return std::nullopt;
		if (end == std::string_view::npos) {
			raw = {};
			if (i + 1 != values.size())
				return std::nullopt;
			break;
		}
		raw.remove_prefix(end + 1);
	}
	while (!raw.empty() && raw.front() == ' ')
		raw.remove_prefix(1);
	if (!raw.empty())
		return std::nullopt;
	return std::array<int, 4>{values[2], values[3], values[4], values[5]};
}

inline std::optional<Bounds> element_bounds(const ProcessedElement &element)
{
	if (const auto whole = whole_bounds(element.tags()))
		return Bounds{(*whole)[0], (*whole)[1], (*whole)[2], (*whole)[3]};
	bool any = false;
	Bounds bounds{std::numeric_limits<int>::max(), std::numeric_limits<int>::max(),
			std::numeric_limits<int>::min(), std::numeric_limits<int>::min()};
	const auto add = [&](const ProcessedNode &node) {
		any = true;
		bounds.min_x = std::min(bounds.min_x, node.x);
		bounds.min_z = std::min(bounds.min_z, node.z);
		bounds.max_x = std::max(bounds.max_x, node.x);
		bounds.max_z = std::max(bounds.max_z, node.z);
	};
	if (element.is_node())
		add(element.as_node());
	else if (element.is_way()) {
		for (const auto &node : element.as_way().nodes)
			add(node);
	} else if (element.is_relation()) {
		for (const auto &member : element.as_relation().members)
			if (member.way)
				for (const auto &node : member.way->nodes)
					add(node);
	}
	return any ? std::optional<Bounds>(bounds) : std::nullopt;
}

inline std::optional<std::vector<Ring>> parse_rings(std::string_view text)
{
	std::vector<Ring> rings;
	while (!text.empty()) {
		const auto end = text.find(';');
		auto line = text.substr(0, end);
		Ring ring;
		while (!line.empty()) {
			while (!line.empty() && line.front() == ' ')
				line.remove_prefix(1);
			const auto space = line.find(' ');
			const auto token = line.substr(0, space);
			const auto comma = token.find(',');
			if (comma == std::string_view::npos)
				return std::nullopt;
			int x = 0, z = 0;
			const auto [xp, xe] = std::from_chars(token.data(), token.data() + comma, x);
			const auto [zp, ze] = std::from_chars(
					token.data() + comma + 1, token.data() + token.size(), z);
			if (xe != std::errc{} || ze != std::errc{} || xp != token.data() + comma ||
					zp != token.data() + token.size())
				return std::nullopt;
			ring.emplace_back(x, z);
			if (space == std::string_view::npos) {
				line = {};
				break;
			}
			line.remove_prefix(space + 1);
		}
		if (ring.size() < 4)
			return std::nullopt;
		const auto &first = ring.front(), &last = ring.back();
		if (first != last && (std::abs(first.first - last.first) > 1 ||
									 std::abs(first.second - last.second) > 1))
			return std::nullopt;
		rings.push_back(std::move(ring));
		if (end == std::string_view::npos)
			break;
		text.remove_prefix(end + 1);
	}
	return rings.empty() ? std::nullopt
						 : std::optional<std::vector<Ring>>(std::move(rings));
}

struct Rings
{
	std::vector<Ring> outer;
	std::vector<Ring> inner;
};

inline std::optional<Rings> element_rings(const ProcessedElement &element)
{
	if (const auto found = element.tags().find("arnis:model_outline");
			found != element.tags().end()) {
		const auto split = std::string_view(found->second).find('|');
		const auto whole = std::string_view(found->second);
		auto outer = parse_rings(whole.substr(0, split));
		if (!outer)
			return std::nullopt;
		if (split == std::string_view::npos)
			return Rings{std::move(*outer), {}};
		auto inner = parse_rings(whole.substr(split + 1));
		if (!inner)
			return std::nullopt;
		return Rings{std::move(*outer), std::move(*inner)};
	}
	// Like Rust's rings_of: once the parser supplied a whole-element footprint,
	// an absent outline means the source geometry is not known whole enough to
	// use as an area. Do not silently substitute a clipped chunk ring.
	if (element.tags().contains("arnis:model_footprint"))
		return std::nullopt;
	Rings result;
	if (element.is_way()) {
		const auto &way = element.as_way();
		if (way.nodes.size() < 4)
			return std::nullopt;
		const auto &first = way.nodes.front(), &last = way.nodes.back();
		if (first.id != last.id &&
				(std::abs(first.x - last.x) > 1 || std::abs(first.z - last.z) > 1))
			return std::nullopt;
		Ring ring;
		for (const auto &node : way.nodes)
			ring.emplace_back(node.x, node.z);
		result.outer.push_back(std::move(ring));
	} else if (element.is_relation()) {
		std::vector<std::vector<ProcessedNode>> outer_ways, inner_ways;
		for (const auto &member : element.as_relation().members) {
			if (!member.way)
				continue;
			if (member.role == ProcessedMemberRole::Outer)
				outer_ways.push_back(member.way->nodes);
			else if (member.role == ProcessedMemberRole::Inner)
				inner_ways.push_back(member.way->nodes);
		}
		const auto close = [](std::vector<std::vector<ProcessedNode>> ways)
				-> std::optional<std::vector<Ring>> {
			merge_way_segments(ways);
			if (ways.empty())
				return std::nullopt;
			std::vector<Ring> rings;
			rings.reserve(ways.size());
			for (const auto &nodes : ways) {
				if (nodes.size() < 4)
					return std::nullopt;
				const auto &first = nodes.front(), &last = nodes.back();
				if (first.id != last.id && (std::abs(first.x - last.x) > 1 ||
												   std::abs(first.z - last.z) > 1))
					return std::nullopt;
				Ring ring;
				ring.reserve(nodes.size());
				for (const auto &node : nodes)
					ring.emplace_back(node.x, node.z);
				rings.push_back(std::move(ring));
			}
			return rings;
		};
		const auto outer = close(std::move(outer_ways));
		if (!outer)
			return std::nullopt;
		result.outer = *outer;
		if (const auto inner = close(std::move(inner_ways)))
			result.inner = *inner;
	}
	return result.outer.empty() ? std::nullopt : std::optional<Rings>(std::move(result));
}

inline void merge_spans(Spans &spans)
{
	std::sort(spans.begin(), spans.end());
	Spans merged;
	for (const auto &[from, to] : spans) {
		if (merged.empty() || merged.back().second < from)
			merged.emplace_back(from, to);
		else
			merged.back().second = std::max(merged.back().second, to);
	}
	spans = std::move(merged);
}

inline std::vector<Spans> filled(const std::vector<Ring> &rings, int z0, int z1)
{
	std::vector<Spans> rows(static_cast<std::size_t>(std::max(z1 - z0, 0)));
	std::vector<std::pair<int, double>> crossings;
	for (const auto &ring : rings) {
		crossings.clear();
		for (std::size_t i = 0; i < ring.size(); ++i) {
			const auto *a = &ring[i], *b = &ring[(i + 1) % ring.size()];
			if (a->second > b->second)
				std::swap(a, b);
			const int from_z = std::max(static_cast<int>(a->second), z0);
			const int to_z = std::min(static_cast<int>(b->second), z1);
			for (int z = from_z; z < to_z; ++z) {
				const double along = (z + 0.5 - a->second) / (b->second - a->second);
				crossings.emplace_back(z - z0, a->first + (b->first - a->first) * along);
			}
		}
		std::sort(crossings.begin(), crossings.end());
		for (std::size_t i = 1; i < crossings.size(); i += 2)
			if (crossings[i - 1].first == crossings[i].first)
				rows[static_cast<std::size_t>(crossings[i].first)].emplace_back(
						crossings[i - 1].second, crossings[i].second);
	}
	for (auto &row : rows)
		merge_spans(row);
	return rows;
}

inline Spans without(const Spans &area, const Spans &holes)
{
	Spans result;
	for (const auto &[start, end] : area) {
		double from = start;
		for (const auto &[hole_start, hole_end] : holes) {
			if (hole_end <= from || hole_start >= end)
				continue;
			if (hole_start > from)
				result.emplace_back(from, hole_start);
			from = std::max(from, hole_end);
		}
		if (from < end)
			result.emplace_back(from, end);
	}
	return result;
}

struct Area
{
	int z0 = 0;
	std::vector<Spans> rows;
	double size = 0.0;

	static std::optional<Area> of(const Rings &rings)
	{
		int z0 = std::numeric_limits<int>::max(), z1 = std::numeric_limits<int>::min();
		for (const auto &ring : rings.outer)
			for (const auto &[x, z] : ring) {
				(void)x;
				z0 = std::min(z0, static_cast<int>(z));
				z1 = std::max(z1, static_cast<int>(z));
			}
		if (z1 <= z0 || static_cast<std::int64_t>(z1) - z0 > 1'000'000)
			return std::nullopt;
		Area area{z0, filled(rings.outer, z0, z1), 0.0};
		if (!rings.inner.empty()) {
			auto holes = filled(rings.inner, z0, z1);
			for (std::size_t row = 0; row < area.rows.size(); ++row)
				area.rows[row] = without(area.rows[row], holes[row]);
		}
		for (const auto &row : area.rows)
			for (const auto &[from, to] : row)
				area.size += to - from;
		return area.size > 0.0 ? std::optional<Area>(std::move(area)) : std::nullopt;
	}

	bool holds(double x, int z) const
	{
		const auto row = static_cast<std::int64_t>(z) - z0;
		return row >= 0 && row < static_cast<std::int64_t>(rows.size()) &&
			   std::any_of(rows[static_cast<std::size_t>(row)].begin(),
					   rows[static_cast<std::size_t>(row)].end(), [&](const auto &span) {
						   return x >= span.first && x < span.second;
					   });
	}

	double shared(const Area &other) const
	{
		double total = 0.0;
		for (std::size_t row = 0; row < other.rows.size(); ++row) {
			const int z = other.z0 + static_cast<int>(row);
			const auto own_row = static_cast<std::int64_t>(z) - z0;
			if (own_row < 0 || own_row >= static_cast<std::int64_t>(rows.size()))
				continue;
			const auto &a = rows[static_cast<std::size_t>(own_row)];
			const auto &b = other.rows[row];
			std::size_t i = 0, j = 0;
			while (i < a.size() && j < b.size()) {
				const auto &[a0, a1] = a[i];
				const auto &[b0, b1] = b[j];
				total += std::max(0.0, std::min(a1, b1) - std::max(a0, b0));
				if (a1 < b1)
					++i;
				else
					++j;
			}
		}
		return total;
	}
};

inline std::optional<Area> element_area(const ProcessedElement &element)
{
	const auto rings = element_rings(element);
	return rings ? Area::of(*rings) : std::nullopt;
}

// A model owns the whole mapped outline, including an inner courtyard.  Keep
// this separate from element_area(), which describes the actual ground area
// and subtracts holes when deciding whether another footprint overlaps it.
inline std::optional<Area> element_outer_area(const ProcessedElement &element)
{
	const auto rings = element_rings(element);
	return rings ? Area::of(Rings{rings->outer, {}}) : std::nullopt;
}

// Match the walls an existing building keeps where a schematic drawing covers it.
// Rings are kept separately here: a drawing can cover one wall run while leaving
// another run of the same building untouched.
namespace detail
{
struct Standing
{
	std::vector<std::vector<std::pair<int, int>>> rings;
	std::set<std::pair<int, int>> walls;
	Area area;

	static std::optional<Standing> of(const ProcessedElement &element)
	{
		const auto geometry = element_rings(element);
		if (!geometry)
			return std::nullopt;
		auto area = Area::of(*geometry);
		if (!area)
			return std::nullopt;
		Standing out;
		out.area = std::move(*area);
		for (const auto *ring_set : {&geometry->outer, &geometry->inner}) {
			for (const auto &ring : *ring_set) {
				std::vector<std::pair<int, int>> columns;
				for (std::size_t i = 0; i < ring.size(); ++i) {
					const auto &a = ring[i];
					const auto &b = ring[(i + 1) % ring.size()];
					auto line = bresenham::bresenham_line(static_cast<int>(a.first), 0,
							static_cast<int>(a.second), static_cast<int>(b.first), 0,
							static_cast<int>(b.second));
					if (!line.empty())
						line.pop_back();
					for (const auto &[x, unused_y, z] : line) {
						(void)unused_y;
						columns.emplace_back(x, z);
					}
				}
				out.walls.insert(columns.begin(), columns.end());
				out.rings.push_back(std::move(columns));
			}
		}
		return out;
	}

	bool holds(const std::pair<int, int> &at) const
	{
		return walls.contains(at) || area.holds(at.first + 0.5, at.second);
	}
};

constexpr std::array<std::pair<int, int>, 4> SIDES{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

template <typename Off>
void mend(std::vector<bool> &kept, Off &&off)
{
	std::vector<std::size_t> standing;
	for (std::size_t i = 0; i < kept.size(); ++i)
		if (kept[i])
			standing.push_back(i);
	for (std::size_t i = 1; i < standing.size(); ++i) {
		const auto from = standing[i - 1] + 1;
		const auto to = standing[i];
		bool has_off = false;
		for (std::size_t index = from; index < to; ++index)
			has_off |= off(index);
		if (to - from <= 7 && !has_off)
			std::fill(kept.begin() + from, kept.begin() + to, true);
	}
	for (std::size_t start = 0; start < kept.size();) {
		std::size_t end = start + 1;
		while (end < kept.size() && kept[end] == kept[start])
			++end;
		if (kept[start] && end - start < 3)
			std::fill(kept.begin() + start, kept.begin() + end, false);
		start = end;
	}
}
} // namespace detail

template <typename Drawn, typename Cleared>
inline std::vector<std::pair<int, int>> walls_among(const ProcessedElement &element,
		Bounds bounds, Drawn &&drawn, Cleared &&cleared, int deep)
{
	const auto standing = detail::Standing::of(element);
	if (!standing)
		return {};
	const auto left = [&](const std::pair<int, int> &c) {
		return standing->holds(c) && !cleared(c);
	};
	const auto room = [&](const std::pair<int, int> &c) {
		return standing->holds(c) && !standing->walls.contains(c);
	};
	const auto gone = [&](const std::pair<int, int> &c) { return room(c) && drawn(c); };
	const auto shut = [&](const std::pair<int, int> &c,
							  const std::set<std::pair<int, int>> &walls) {
		const auto between = [&](const std::pair<int, int> &side) {
			const auto at = [&](int i) {
				return std::pair{c.first + side.first * i, c.second + side.second * i};
			};
			const auto rooms = [&](int way) {
				int count = 0;
				for (int i = 1; i <= deep && gone(at(way * i)); ++i)
					++count;
				return count;
			};
			const int before = rooms(-1) + 1, behind = rooms(1) + 1;
			const auto wall = at(-before), next = at(behind);
			return before + behind <= deep + 1 && walls.contains(wall) && drawn(wall) &&
				   left(next) && room(next);
		};
		if (!gone(c))
			return false;
		return std::any_of(detail::SIDES.begin(), detail::SIDES.end(), between);
	};
	const auto closes = [&](const std::pair<int, int> &c) {
		for (int dx = -1; dx <= 1; ++dx)
			for (int dz = -1; dz <= 1; ++dz) {
				const std::pair near{c.first + dx, c.second + dz};
				if (left(near) || shut(near, standing->walls))
					return true;
			}
		return false;
	};
	const int far = deep + 3;
	const auto off = [&](const std::pair<int, int> &c) {
		for (const auto &side : detail::SIDES) {
			const auto at = [&](int i) {
				return std::pair{c.first + side.first * i, c.second + side.second * i};
			};
			int count = 0;
			for (int i = 1; i <= far && room(at(i)) && !left(at(i)); ++i)
				++count;
			const auto end = at(count + 1);
			if (count == far ||
					(count > 0 && standing->walls.contains(end) && !left(end)))
				return true;
		}
		return false;
	};

	std::set<std::pair<int, int>> kept_walls;
	for (const auto &ring : standing->rings) {
		if (ring.empty())
			continue;
		std::optional<std::size_t> first;
		for (std::size_t i = 0; i < ring.size(); ++i)
			if (!drawn(ring[i])) {
				first = i;
				break;
			}
		if (!first) {
			first = 0;
			for (std::size_t i = 1; i < ring.size(); ++i) {
				const auto a = std::tuple{closes(ring[i]), !off(ring[i]), ring[i]};
				const auto b = std::tuple{
						closes(ring[*first]), !off(ring[*first]), ring[*first]};
				if (a < b)
					first = i;
			}
		}
		std::vector<std::pair<int, int>> round;
		round.reserve(ring.size());
		round.insert(round.end(), ring.begin() + *first, ring.end());
		round.insert(round.end(), ring.begin(), ring.begin() + *first);
		for (std::size_t begin = 0; begin < round.size();) {
			std::size_t end = begin + 1;
			const bool is_drawn = drawn(round[begin]);
			while (end < round.size() && drawn(round[end]) == is_drawn)
				++end;
			if (is_drawn) {
				std::vector<bool> kept(end - begin);
				for (std::size_t i = begin; i < end; ++i)
					kept[i - begin] = closes(round[i]);
				detail::mend(kept, [&](std::size_t i) { return off(round[begin + i]); });
				for (std::size_t i = begin; i < end; ++i)
					if (kept[i - begin])
						kept_walls.insert(round[i]);
			}
			begin = end;
		}
	}

	const double columns = standing->area.size + standing->walls.size() / 2.0 + 1.0;
	std::size_t hits = 0;
	std::vector<std::pair<int, int>> result;
	for (int z = bounds.min_z; z <= bounds.max_z; ++z)
		for (int x = bounds.min_x; x <= bounds.max_x; ++x) {
			const std::pair c{x, z};
			if (!drawn(c) || !standing->holds(c))
				continue;
			if (2.0 * ++hits >= columns)
				return {};
			if (kept_walls.contains(c) || shut(c, kept_walls))
				result.push_back(c);
		}
	return result;
}
} // namespace model_footprint

// Prefer the parser's extract-wide anchor when a streamed chunk contains only
// part of an OSM element; otherwise use the same signed integer centroid as Rust.
inline std::optional<std::pair<int, int>> model_element_anchor(
		const ProcessedElement &element)
{
	const auto &tags = element.tags();
	if (const auto found = tags.find("arnis:model_footprint"); found != tags.end()) {
		std::array<int, 6> values{};
		std::string_view raw = found->second;
		bool valid = true;
		for (std::size_t i = 0; i < values.size(); ++i) {
			while (!raw.empty() && raw.front() == ' ')
				raw.remove_prefix(1);
			const auto end = raw.find(' ');
			const auto token = raw.substr(0, end);
			const auto [ptr, error] =
					std::from_chars(token.data(), token.data() + token.size(), values[i]);
			if (token.empty() || error != std::errc{} ||
					ptr != token.data() + token.size()) {
				valid = false;
				break;
			}
			if (end == std::string_view::npos) {
				raw = {};
				if (i + 1 != values.size())
					valid = false;
				break;
			}
			raw.remove_prefix(end + 1);
		}
		while (!raw.empty() && raw.front() == ' ')
			raw.remove_prefix(1);
		if (valid && raw.empty())
			return std::pair{values[0], values[1]};
	}

	std::int64_t sum_x = 0, sum_z = 0, count = 0;
	const auto add = [&](const ProcessedNode &node) {
		sum_x += node.x;
		sum_z += node.z;
		++count;
	};
	if (element.is_node())
		return std::pair{element.as_node().x, element.as_node().z};
	if (element.is_way()) {
		for (const auto &node : element.as_way().nodes)
			add(node);
	} else if (element.is_relation()) {
		for (const auto &member : element.as_relation().members)
			for (const auto &node : member.way->nodes)
				add(node);
	}
	if (count == 0)
		return std::nullopt;
	return std::pair{static_cast<int>(sum_x / count), static_cast<int>(sum_z / count)};
}
} // namespace arnis
