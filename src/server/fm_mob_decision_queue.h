// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "irrlichttypes.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <limits>
#include <string>
#include <utility>

struct FmMobDecisionRequest
{
	u16 object_id = 0;
	std::string guid;
	u32 queued_at = 0;
	bool wild = true;
};

// Server-thread FIFO queues reserve service for distance tiers and both wild
// and managed populations during sustained load.
class FmMobDecisionQueue
{
public:
	static constexpr std::size_t MAX_PENDING = 65536;

	bool enqueue(
			u16 object_id, const std::string &guid, u8 tier, bool wild, u32 queued_at)
	{
		if (!object_id)
			return false;
		if (m_size >= MAX_PENDING) {
			if (m_rejected_admissions < std::numeric_limits<u32>::max())
				++m_rejected_admissions;
			return false;
		}
		const std::size_t index = (tier < 2 ? tier : 2) * 2 + (wild ? 0 : 1);
		m_queues[index].push_back({object_id, guid, queued_at, wild});
		++m_size;
		return true;
	}

	void promote(u16 object_id, const std::string &guid)
	{
		for (std::size_t index = 0; index < m_queues.size(); ++index) {
			if (index < 2)
				continue;
			auto &queue = m_queues[index];
			for (auto it = queue.begin(); it != queue.end(); ++it) {
				if (it->object_id != object_id || it->guid != guid)
					continue;
				// Keep the promoted request at the head so queue aging can see it;
				// aging examines each queue's front entry only.
				m_queues[it->wild ? 0 : 1].push_front(std::move(*it));
				queue.erase(it);
				return;
			}
		}
	}

	std::size_t cancel(u16 object_id, const std::string &guid)
	{
		std::size_t removed = 0;
		for (auto &queue : m_queues) {
			for (auto it = queue.begin(); it != queue.end();) {
				if (it->object_id == object_id && it->guid == guid) {
					it = queue.erase(it);
					++removed;
					--m_size;
				} else {
					++it;
				}
			}
		}
		return removed;
	}

	void clear()
	{
		for (auto &queue : m_queues)
			queue.clear();
		m_size = 0;
	}

	template <typename Callback>
	std::size_t process(std::size_t limit, u32 now, u32 age_seconds, Callback &&callback)
	{
		// Prefer near work while guaranteeing managed residents and far-tier
		// populations regular service even when a nearer population is busy.
		static constexpr std::array<std::size_t, 12> service_schedule = {
				0, 0, 1, 0, 2, 3, 0, 4, 5, 2, 1, 3};
		std::size_t processed = 0;
		while (processed < limit && m_size > 0) {
			const std::size_t preferred = service_schedule[m_cursor];
			m_cursor = (m_cursor + 1) % service_schedule.size();
			std::size_t selected = m_queues.size();
			m_age_service_count = (m_age_service_count + 1) % service_schedule.size();
			if (m_age_service_count == 0) {
				u32 oldest_wait = age_seconds;
				for (std::size_t tier = 0; tier < m_queues.size(); ++tier) {
					if (m_queues[tier].empty())
						continue;
					const u32 waited = now - m_queues[tier].front().queued_at;
					if (waited >= age_seconds &&
							(selected == m_queues.size() || waited > oldest_wait)) {
						selected = tier;
						oldest_wait = waited;
					}
				}
			}
			if (selected == m_queues.size()) {
				for (std::size_t offset = 0; offset < m_queues.size(); ++offset) {
					const std::size_t tier = (preferred + offset) % m_queues.size();
					if (!m_queues[tier].empty()) {
						selected = tier;
						break;
					}
				}
			}
			if (selected == m_queues.size())
				break;
			auto request = std::move(m_queues[selected].front());
			m_queues[selected].pop_front();
			--m_size;
			++processed;
			callback(request);
		}
		return processed;
	}

	std::array<std::size_t, 6> pendingCounts() const
	{
		std::array<std::size_t, 6> counts{};
		for (std::size_t i = 0; i < m_queues.size(); ++i)
			counts[i] = m_queues[i].size();
		return counts;
	}

	std::size_t size() const { return m_size; }

	u32 consumeRejectedAdmissions()
	{
		const u32 result = m_rejected_admissions;
		m_rejected_admissions = 0;
		return result;
	}

	u32 oldestWait(u32 now) const
	{
		u32 oldest = 0;
		for (const auto &queue : m_queues) {
			if (!queue.empty())
				oldest = std::max(oldest, now - queue.front().queued_at);
		}
		return oldest;
	}

private:
	std::array<std::deque<FmMobDecisionRequest>, 6> m_queues;
	std::size_t m_size = 0;
	std::size_t m_cursor = 0;
	std::size_t m_age_service_count = 0;
	u32 m_rejected_admissions = 0;
};
