// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_execution.h"

#include <cmath>

namespace fm_village_core
{
namespace
{
constexpr std::size_t MAX_RESIDENTS = 128;
constexpr double SESSION_SECONDS = 60;
constexpr std::int64_t MAX_SEQUENCE = (1LL << 53);

bool valid_key(const std::string &village, const std::string &resident,
		std::int64_t job_id, std::int64_t token, double now)
{
	return LeaseBook::valid_identifier(village) &&
		   LeaseBook::valid_identifier(resident) && job_id >= 1 && job_id <= 2147483647 &&
		   token >= 1 && token <= MAX_SEQUENCE && std::isfinite(now) && now >= 0 &&
		   std::isfinite(now + SESSION_SECONDS);
}
} // namespace

const char *ExecutionBook::command_name(ExecutionCommand command)
{
	switch (command) {
	case ExecutionCommand::Travel:
		return "travel";
	case ExecutionCommand::Work:
		return "work";
	case ExecutionCommand::Wait:
		return "wait";
	case ExecutionCommand::Done:
		return "done";
	case ExecutionCommand::Release:
		return "release";
	case ExecutionCommand::Lost:
		return "lost";
	}
	return "lost";
}

ExecutionDecision ExecutionBook::decide(
		ExecutionCommand command, const Session &session, std::int64_t receipt) const
{
	return {command, receipt, session.deadline};
}

ExecutionBook::Session &ExecutionBook::session(const std::string &village,
		const std::string &resident, std::int64_t job, std::int64_t token, double now)
{
	if (sessions_[village].size() >= MAX_RESIDENTS &&
			sessions_[village].find(resident) == sessions_[village].end())
		prune_village(village, now);
	auto &entry = sessions_[village][resident];
	if (entry.job_id != job || entry.token != token)
		entry = Session{job, token, Phase::Traveling, now + SESSION_SECONDS, 0};
	return entry;
}

ExecutionDecision ExecutionBook::step(const std::string &village,
		const std::string &resident, std::int64_t job, std::int64_t token, double now,
		bool arrived, bool moving)
{
	if (!valid_key(village, resident, job, token, now) ||
			!leases_.holds(village, resident, job, token, now))
		return {};
	Session &entry = session(village, resident, job, token, now);
	const auto decision = fm_village_behavior_tree::tick_job({entry.phase, arrived,
			moving, now <= entry.deadline, entry.next_receipt < MAX_SEQUENCE});
	entry.phase = decision.phase;
	if (decision.start_work_deadline)
		entry.deadline = now + SESSION_SECONDS;
	switch (decision.action) {
	case fm_village_behavior_tree::Action::Travel:
		return decide(ExecutionCommand::Travel, entry);
	case fm_village_behavior_tree::Action::Work:
		if (entry.next_receipt < MAX_SEQUENCE)
			return decide(ExecutionCommand::Work, entry, ++entry.next_receipt);
		entry.phase = Phase::Released;
		return decide(ExecutionCommand::Release, entry);
	case fm_village_behavior_tree::Action::Done:
		return decide(ExecutionCommand::Done, entry);
	case fm_village_behavior_tree::Action::Release:
		return decide(ExecutionCommand::Release, entry);
	}
	return {};
}

bool ExecutionBook::retarget(const std::string &village, const std::string &resident,
		std::int64_t job, std::int64_t token, double now)
{
	if (!valid_key(village, resident, job, token, now) ||
			!leases_.holds(village, resident, job, token, now))
		return false;
	Session &entry = session(village, resident, job, token, now);
	if (entry.phase == Phase::Released || entry.phase == Phase::Completed)
		return false;
	entry.phase = Phase::Traveling;
	entry.deadline = now + SESSION_SECONDS;
	return true;
}

ExecutionDecision ExecutionBook::finish(const std::string &village,
		const std::string &resident, std::int64_t job, std::int64_t token,
		std::int64_t receipt, HandlerResult result, double now)
{
	const auto village_it = sessions_.find(village);
	if (!valid_key(village, resident, job, token, now) || receipt < 1 ||
			village_it == sessions_.end() ||
			!leases_.holds(village, resident, job, token, now))
		return {};
	const auto resident_it = village_it->second.find(resident);
	if (resident_it == village_it->second.end())
		return {};
	Session &entry = resident_it->second;
	if ((entry.phase != Phase::Working && entry.phase != Phase::Traveling) ||
			receipt != entry.next_receipt)
		return {};
	if (result == HandlerResult::Wait)
		return decide(ExecutionCommand::Wait, entry, receipt);
	entry.phase = result == HandlerResult::Done ? Phase::Completed : Phase::Released;
	return decide(result == HandlerResult::Done ? ExecutionCommand::Done
												: ExecutionCommand::Release,
			entry, receipt);
}

bool ExecutionBook::forget(const std::string &village, const std::string &resident,
		std::int64_t job, std::int64_t token)
{
	const auto village_it = sessions_.find(village);
	if (village_it == sessions_.end())
		return false;
	const auto resident_it = village_it->second.find(resident);
	if (resident_it == village_it->second.end() || resident_it->second.job_id != job ||
			resident_it->second.token != token)
		return false;
	village_it->second.erase(resident_it);
	if (village_it->second.empty())
		sessions_.erase(village_it);
	return true;
}

void ExecutionBook::prune_village(const std::string &id, double now)
{
	const auto village_it = sessions_.find(id);
	if (village_it == sessions_.end())
		return;
	for (auto it = village_it->second.begin(); it != village_it->second.end();) {
		const Session &entry = it->second;
		if (!leases_.holds(id, it->first, entry.job_id, entry.token, now))
			it = village_it->second.erase(it);
		else
			++it;
	}
	if (village_it->second.empty())
		sessions_.erase(village_it);
}

std::size_t ExecutionBook::resident_count(const std::string &id) const
{
	const auto village_it = sessions_.find(id);
	return village_it == sessions_.end() ? 0 : village_it->second.size();
}

} // namespace fm_village_core
