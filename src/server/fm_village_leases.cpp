// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "fm_village_leases.h"

#include <algorithm>
#include <cmath>

namespace fm_village_core
{
namespace
{
constexpr std::size_t MAX_JOBS = 512;
constexpr std::size_t MAX_RESIDENTS = 128;
constexpr std::size_t MAX_VILLAGES = 256;
constexpr std::int64_t MAX_TOKEN = (1LL << 53);

bool identifier_valid(const std::string &value)
{
	if (value.empty() || value.size() > 64)
		return false;
	for (unsigned char c : value) {
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
					(c >= '0' && c <= '9') || c == '_'))
			return false;
	}
	return true;
}

bool valid_position(const std::optional<v3opos_t> &pos)
{
	if (!pos)
		return true;
	return std::isfinite(pos->X) && std::isfinite(pos->Y) && std::isfinite(pos->Z);
}

bool valid_record(const LeaseRecord &record, double now)
{
	return record.job_id >= 1 && record.job_id <= 2147483647 && record.token >= 1 &&
		   record.token <= MAX_TOKEN && identifier_valid(record.resident) &&
		   std::isfinite(record.expires) && record.expires >= 0 &&
		   valid_position(record.target) && valid_position(record.work_pos) && now >= 0 &&
		   std::isfinite(now);
}

bool valid_duration(double now, double duration)
{
	return std::isfinite(now) && std::isfinite(duration) && now >= 0 && duration >= 1 &&
		   duration <= 300 && std::isfinite(now + duration);
}
} // namespace

bool LeaseBook::valid_identifier(const std::string &value)
{
	return identifier_valid(value);
}

LeaseBook::Village *LeaseBook::village(const std::string &id, bool create)
{
	auto existing = villages.find(id);
	if (existing != villages.end())
		return &existing->second;
	if (!create || !valid_identifier(id) || villages.size() >= MAX_VILLAGES)
		return nullptr;
	return &villages.emplace(id, Village{}).first->second;
}

void LeaseBook::prune(const std::string &id, double now)
{
	Village *entry = village(id, false);
	if (!entry)
		return;
	for (auto it = entry->jobs.begin(); it != entry->jobs.end();) {
		if (it->second.expires <= now) {
			entry->residents.erase(it->second.resident);
			it = entry->jobs.erase(it);
		} else {
			++it;
		}
	}
}

bool LeaseBook::synchronize(
		const std::string &id, const std::vector<LeaseRecord> &snapshot, double now)
{
	if (!valid_identifier(id) || !std::isfinite(now) || now < 0 ||
			snapshot.size() > MAX_JOBS ||
			(villages.find(id) == villages.end() && villages.size() >= MAX_VILLAGES &&
					!snapshot.empty()))
		return false;

	// Validate and construct first, so malformed mirror data cannot erase a valid
	// existing reservation. Expired mirrors are omitted without losing the token
	// watermark. No storage held by this function includes a pointer into Lua.
	Village next;
	const auto previous = villages.find(id);
	if (previous != villages.end())
		next.next_token = previous->second.next_token;
	for (const auto &record : snapshot) {
		if (!valid_record(record, now))
			return false;
		next.next_token = std::max(next.next_token, record.token + 1);
		if (!next.jobs.emplace(record.job_id, record).second ||
				!next.residents.emplace(record.resident, record.job_id).second)
			return false;
	}
	if (next.jobs.size() > MAX_JOBS || next.residents.size() > MAX_RESIDENTS)
		return false;
	for (auto it = next.jobs.begin(); it != next.jobs.end();) {
		if (it->second.expires <= now)
			it = next.jobs.erase(it);
		else
			++it;
	}
	next.residents.clear();
	for (const auto &entry : next.jobs)
		next.residents.emplace(entry.second.resident, entry.first);
	if (next.jobs.empty() && snapshot.empty()) {
		villages.erase(id);
		return true;
	}
	villages[id] = std::move(next);
	return true;
}

std::optional<LeaseRecord> LeaseBook::acquire(const std::string &id,
		const std::string &resident, std::int64_t job_id, double duration,
		const std::optional<v3opos_t> &target, const std::optional<v3opos_t> &work_pos,
		double now)
{
	if (!valid_identifier(id) || !valid_identifier(resident) || job_id < 1 ||
			job_id > 2147483647 || !valid_duration(now, duration) ||
			!valid_position(target) || !valid_position(work_pos))
		return std::nullopt;
	Village *entry = village(id, true);
	if (!entry)
		return std::nullopt;
	prune(id, now);
	if (entry->jobs.find(job_id) != entry->jobs.end() ||
			entry->residents.find(resident) != entry->residents.end() ||
			entry->jobs.size() >= MAX_JOBS ||
			(entry->residents.find(resident) == entry->residents.end() &&
					entry->residents.size() >= MAX_RESIDENTS))
		return std::nullopt;
	if (entry->next_token < 1 || entry->next_token > MAX_TOKEN)
		return std::nullopt;
	LeaseRecord record{
			job_id, entry->next_token++, resident, now + duration, target, work_pos};
	entry->jobs.emplace(job_id, record);
	entry->residents.emplace(resident, job_id);
	return record;
}

bool LeaseBook::holds(const std::string &id, const std::string &resident,
		std::int64_t job_id, std::int64_t token, double now)
{
	if (!std::isfinite(now) || now < 0)
		return false;
	Village *entry = village(id, false);
	if (!entry)
		return false;
	prune(id, now);
	const auto job = entry->jobs.find(job_id);
	return job != entry->jobs.end() && job->second.token == token &&
		   job->second.resident == resident;
}

bool LeaseBook::renew(const std::string &id, const std::string &resident,
		std::int64_t job_id, std::int64_t token, double duration, double now)
{
	if (!valid_duration(now, duration))
		return false;
	Village *entry = village(id, false);
	if (!entry)
		return false;
	prune(id, now);
	const auto job = entry->jobs.find(job_id);
	if (job == entry->jobs.end() || job->second.token != token ||
			job->second.resident != resident)
		return false;
	job->second.expires = now + duration;
	return true;
}

bool LeaseBook::release(const std::string &id, const std::string &resident,
		std::int64_t job_id, std::int64_t token, double now)
{
	if (!std::isfinite(now) || now < 0)
		return false;
	Village *entry = village(id, false);
	if (!entry)
		return false;
	prune(id, now);
	const auto job = entry->jobs.find(job_id);
	if (job == entry->jobs.end() || job->second.token != token ||
			job->second.resident != resident)
		return false;
	entry->residents.erase(resident);
	entry->jobs.erase(job);
	return true;
}

} // namespace fm_village_core
