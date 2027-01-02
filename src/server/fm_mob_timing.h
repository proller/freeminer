// Bounded rolling timing samples for native mob update phases.
#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

enum class FmMobTimingPhase : std::size_t
{
	Decision,
	MovementControl,
	Physics,
	Stats,
	Weather,
	Breathing,
	StaticSync,
	MapBlockSave,
	Count,
};

struct FmMobTimingWindow
{
	static constexpr std::size_t SAMPLE_COUNT = 128;

	void add(std::uint64_t elapsed_us, std::uint64_t serialized_bytes = 0)
	{
		++count;
		total_us += elapsed_us;
		max_us = std::max(max_us, elapsed_us);
		bytes_total += serialized_bytes;
		samples[next] = elapsed_us;
		next = (next + 1) % samples.size();
		sample_count = std::min(sample_count + 1, samples.size());
	}

	std::uint64_t percentile(std::size_t percentile) const
	{
		if (sample_count == 0)
			return 0;
		auto sorted = samples;
		std::sort(sorted.begin(), sorted.begin() + sample_count);
		const std::size_t rank = (percentile * sample_count + 99) / 100;
		return sorted[std::max<std::size_t>(rank, 1) - 1];
	}

	void clear()
	{
		count = 0;
		total_us = 0;
		max_us = 0;
		bytes_total = 0;
		sample_count = 0;
		next = 0;
	}

	std::array<std::uint64_t, SAMPLE_COUNT> samples{};
	std::size_t sample_count = 0;
	std::size_t next = 0;
	std::uint64_t count = 0;
	std::uint64_t total_us = 0;
	std::uint64_t max_us = 0;
	std::uint64_t bytes_total = 0;
};
