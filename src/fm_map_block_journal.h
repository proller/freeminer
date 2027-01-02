// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <deque>
#include <mutex>
#include <vector>

#include "irrlichttypes_bloated.h"

struct FmMapBlockChange
{
	u64 sequence = 0;
	v3bpos_t position;
};

class FmMapBlockJournal
{
public:
	static constexpr size_t CHANGE_LOG_CAPACITY = 4096;

	void record(const v3bpos_t &position)
	{
		std::lock_guard lock(m_mutex);
		m_changes.push_back({++m_sequence, position});
		if (m_changes.size() > CHANGE_LOG_CAPACITY)
			m_changes.pop_front();
	}

	bool changesSince(u64 sequence, std::vector<FmMapBlockChange> &changes,
			u64 &latest_sequence) const
	{
		std::lock_guard lock(m_mutex);
		changes.clear();
		latest_sequence = m_sequence;
		if (!m_changes.empty() && sequence < m_changes.front().sequence - 1)
			return false;
		for (const FmMapBlockChange &change : m_changes)
			if (change.sequence > sequence)
				changes.push_back(change);
		return true;
	}

private:
	mutable std::mutex m_mutex;
	std::deque<FmMapBlockChange> m_changes;
	u64 m_sequence = 0;
};
