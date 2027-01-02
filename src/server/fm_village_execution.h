// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "fm_village_leases.h"
#include "fm_village_behavior_tree.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace fm_village_core
{

enum class ExecutionCommand
{
	Travel,
	Work,
	Wait,
	Done,
	Release,
	Lost
};

struct ExecutionDecision
{
	ExecutionCommand command = ExecutionCommand::Lost;
	std::int64_t receipt = 0;
	double deadline = 0;
};

enum class HandlerResult
{
	Wait,
	Done,
	Fail
};

// Main-thread work orchestration, not a durable action journal. Each live lease
// has at most one owner. The game adapter still executes actual world actions.
class ExecutionBook
{
private:
	using Phase = fm_village_behavior_tree::Phase;
	struct Session
	{
		std::int64_t job_id = 0;
		std::int64_t token = 0;
		Phase phase = Phase::Traveling;
		double deadline = 0;
		std::int64_t next_receipt = 0;
	};
	using Residents = std::map<std::string, Session>;
	std::map<std::string, Residents> sessions_;
	LeaseBook &leases_;

	ExecutionDecision decide(ExecutionCommand command, const Session &session,
			std::int64_t receipt = 0) const;
	Session &session(const std::string &village, const std::string &resident,
			std::int64_t job_id, std::int64_t token, double now);

public:
	static const char *command_name(ExecutionCommand command);
	explicit ExecutionBook(LeaseBook &leases) : leases_(leases) {}

	ExecutionDecision step(const std::string &village, const std::string &resident,
			std::int64_t job_id, std::int64_t token, double now, bool arrived,
			bool moving);
	bool retarget(const std::string &village, const std::string &resident,
			std::int64_t job_id, std::int64_t token, double now);
	ExecutionDecision finish(const std::string &village, const std::string &resident,
			std::int64_t job_id, std::int64_t token, std::int64_t receipt,
			HandlerResult result, double now);
	bool forget(const std::string &village, const std::string &resident,
			std::int64_t job_id, std::int64_t token);

	void prune_village(const std::string &id, double now);
	std::size_t resident_count(const std::string &id) const;
};

} // namespace fm_village_core
