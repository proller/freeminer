// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "irr_v3d.h"

namespace fm_village_core
{

// Process-local reservations only. Durable jobs, inventory and world mutations
// stay outside this component. Every operation is on the owning server thread.
struct LeaseRecord
{
	std::int64_t job_id = 0;
	std::int64_t token = 0;
	std::string resident;
	double expires = 0;
	std::optional<v3opos_t> target;
	std::optional<v3opos_t> work_pos;
};

class LeaseBook
{
private:
	struct Village
	{
		std::map<std::int64_t, LeaseRecord> jobs;
		std::map<std::string, std::int64_t> residents;
		std::int64_t next_token = 1;
	};
	std::map<std::string, Village> villages;

	Village *village(const std::string &id, bool create);
	void prune(const std::string &id, double now);

public:
	static bool valid_identifier(const std::string &value);
	bool holds(const std::string &id, const std::string &resident, std::int64_t job_id,
			std::int64_t token, double now);
	// A malformed snapshot leaves the current ledger untouched. Empty snapshots
	// discard all leases for that village, including after a Lua mod reload.
	bool synchronize(
			const std::string &id, const std::vector<LeaseRecord> &snapshot, double now);

	// Return the reservation copy and a fresh positive token on success. The
	// same job and one job per resident are exclusive until release or expiry.
	std::optional<LeaseRecord> acquire(const std::string &id, const std::string &resident,
			std::int64_t job_id, double duration, const std::optional<v3opos_t> &target,
			const std::optional<v3opos_t> &work_pos, double now);

	bool renew(const std::string &id, const std::string &resident, std::int64_t job_id,
			std::int64_t token, double duration, double now);
	bool release(const std::string &id, const std::string &resident, std::int64_t job_id,
			std::int64_t token, double now);
};

} // namespace fm_village_core
