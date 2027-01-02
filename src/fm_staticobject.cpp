// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "staticobject.h"

// fm:
#include <atomic>
#include <deque>
#include <mutex>

namespace
{
std::atomic<u64> fm_static_object_generation{1};
std::mutex fm_static_object_changes_mutex;
std::deque<std::pair<u64, const StaticObjectList *>> fm_static_object_changes;
u64 fm_static_object_change_sequence = 0;
}
// ===

// fm:
StaticObjectList::StaticObjectList() : m_fm_generation(fm_static_object_generation++)
{
}

void StaticObjectList::touchFmGeneration()
{
	m_fm_generation = fm_static_object_generation++;
	std::lock_guard lock(fm_static_object_changes_mutex);
	fm_static_object_changes.emplace_back(++fm_static_object_change_sequence, this);
	if (fm_static_object_changes.size() > FM_CHANGE_LOG_CAPACITY)
		fm_static_object_changes.pop_front();
}

bool StaticObjectList::getFmChangesSince(u64 sequence,
		std::vector<const StaticObjectList *> &changed, u64 &latest_sequence)
{
	std::lock_guard lock(fm_static_object_changes_mutex);
	changed.clear();
	latest_sequence = fm_static_object_change_sequence;
	if (!fm_static_object_changes.empty() &&
			sequence < fm_static_object_changes.front().first - 1)
		return false;
	for (const auto &entry : fm_static_object_changes)
		if (entry.first > sequence)
			changed.push_back(entry.second);
	return true;
}
// ===
