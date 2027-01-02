// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "irrlichttypes.h"
#include "irr_v3d.h"
#include <cstddef>
#include <string>

// Stable diagnostic categories, rather than individual event IDs.
enum class FmMobTraceFamily : unsigned char
{
	Lifecycle,
	Decision,
	Food,
	Reproduction,
	Path,
	Combat,
	Brain,
	Environment,
	Spawn,
	Async,
	Other,
	Count,
};

const char *fm_mob_trace_family_name(FmMobTraceFamily family);
std::size_t fm_mob_trace_family_index(FmMobTraceFamily family);
bool fm_mob_trace_family_by_name(const std::string &name, FmMobTraceFamily &family);

// Reserve one process-wide brain trace capture, bounded by server settings.
bool fm_mob_trace_reserve_brain_capture();
// Process-local identifier used to pair asynchronous brain trace records
// without confusing reused mob/job IDs after a server restart.
const std::string &fm_mob_trace_session_id();

// Immutable selection for one activation. Malformed settings preserve all
// existing logging, rather than silently suppressing diagnostic evidence.
class FmMobTraceSelection
{
public:
	FmMobTraceSelection() = default;
	FmMobTraceSelection(const std::string &species, const std::string &guid,
			const std::string &region = {}, const std::string &families = {});
	static FmMobTraceSelection fromSettings();

	bool accepts(const std::string &species, const std::string &guid,
			const v3opos_t &position, FmMobTraceFamily family) const;
	bool accepts(FmMobTraceFamily family) const;
	bool valid() const { return m_valid; }

private:
	std::string m_species;
	std::string m_guid;
	v3opos_t m_region_center;
	double m_region_radius_sq = 0.0;
	unsigned int m_families =
			(1u << static_cast<unsigned int>(FmMobTraceFamily::Count)) - 1u;
	bool m_has_region = false;
	bool m_valid = true;
};
