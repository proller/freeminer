// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <array>
#include <cstdint>

namespace fm_village_behavior_tree
{
// The job tree is ticked only after ExecutionBook validates lease ownership.
// Its ordered branches preserve terminal states, then handle an arriving
// worker, an ongoing journey, or a failed/expired journey.
enum class Phase : std::uint8_t
{
	Traveling,
	Working,
	Released,
	Completed
};
enum class Action : std::uint8_t
{
	Travel,
	Work,
	Release,
	Done
};
enum class Branch : std::uint8_t
{
	Released,
	Completed,
	Arrived,
	Moving,
	Failed
};

struct Context
{
	Phase phase;
	bool arrived;
	bool moving;
	bool within_deadline;
	bool receipt_available;
};

struct Decision
{
	Action action;
	Phase phase;
	bool start_work_deadline = false;
};

inline constexpr std::array<Branch, 5> job_tree = {Branch::Released, Branch::Completed,
		Branch::Arrived, Branch::Moving, Branch::Failed};

inline Decision tick_job(const Context &ctx)
{
	for (const Branch branch : job_tree) {
		switch (branch) {
		case Branch::Released:
			if (ctx.phase == Phase::Released)
				return {Action::Release, Phase::Released};
			break;
		case Branch::Completed:
			if (ctx.phase == Phase::Completed)
				return {Action::Done, Phase::Completed};
			break;
		case Branch::Arrived:
			if (ctx.arrived) {
				if (ctx.phase == Phase::Traveling)
					return {Action::Work, Phase::Working, true};
				if (ctx.within_deadline && ctx.receipt_available)
					return {Action::Work, Phase::Working};
				return {Action::Release, Phase::Released};
			}
			break;
		case Branch::Moving:
			if (ctx.moving && ctx.within_deadline)
				return {Action::Travel, ctx.phase};
			break;
		case Branch::Failed:
			return {Action::Release, Phase::Released};
		}
	}
	return {Action::Release, Phase::Released};
}
} // namespace fm_village_behavior_tree
