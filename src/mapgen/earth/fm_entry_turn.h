#pragma once

#include <cstddef>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace arnis::landmarks::detail
{

using EntryColumn = std::pair<int, int>;

// Match Rust's `free_turn::apart`: try the whole offsets beside the fractional
// anchor, prefer fewer shared occupied columns, then the closest offset.
inline EntryColumn apart_drawing_columns(const std::set<EntryColumn> &taken,
		const std::set<EntryColumn> &columns, std::pair<double, double> at)
{
	const auto beside = [](double value) {
		const auto nearest = static_cast<int>(std::llround(value));
		if (std::abs(value - nearest) < 0.4)
			return std::pair{nearest, nearest};
		return std::pair{
				static_cast<int>(std::floor(value)), static_cast<int>(std::ceil(value))};
	};
	const auto [x0, x1] = beside(at.first);
	const auto [z0, z1] = beside(at.second);
	std::optional<std::tuple<std::size_t, std::int64_t, int, int>> best;
	for (const int x : {x0, x1}) {
		for (const int z : {z0, z1}) {
			std::size_t overlaps = 0;
			for (const auto &[cx, cz] : columns)
				overlaps += taken.contains({cx + x, cz + z});
			const double dx = static_cast<double>(x) - at.first;
			const double dz = static_cast<double>(z) - at.second;
			const auto cost = std::tuple{overlaps,
					static_cast<std::int64_t>(
							std::llround((dx * dx + dz * dz) * 1'000'000.0)),
					x, z};
			if (!best || cost < *best)
				best = cost;
		}
	}
	return best ? EntryColumn{std::get<2>(*best), std::get<3>(*best)} : EntryColumn{};
}

} // namespace arnis::landmarks::detail
