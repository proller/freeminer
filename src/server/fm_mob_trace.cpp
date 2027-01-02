// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_trace.h"
#include "constants.h"
#include "log.h"
#include "settings.h"
#include <atomic>
#include <cctype>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <random>
#include <sstream>
#include <utility>

namespace
{

std::string trim(const std::string &value)
{
	std::size_t begin = 0;
	std::size_t end = value.size();
	while (begin < end && std::isspace(static_cast<unsigned char>(value[begin])))
		++begin;
	while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])))
		--end;
	return value.substr(begin, end - begin);
}

bool readInteger(
		const std::string &text, long long minimum, long long maximum, long long *value)
{
	const std::string token = trim(text);
	if (token.empty())
		return false;
	char *end = nullptr;
	errno = 0;
	const long long result = std::strtoll(token.c_str(), &end, 10);
	if (errno == ERANGE || end != token.c_str() + token.size() || result < minimum ||
			result > maximum)
		return false;
	*value = result;
	return true;
}

bool parseFamily(const std::string &text, FmMobTraceFamily *family)
{
	static constexpr std::pair<const char *, FmMobTraceFamily> names[] = {
			{"lifecycle", FmMobTraceFamily::Lifecycle},
			{"decision", FmMobTraceFamily::Decision},
			{"food", FmMobTraceFamily::Food},
			{"birth", FmMobTraceFamily::Reproduction},
			{"reproduction", FmMobTraceFamily::Reproduction},
			{"path", FmMobTraceFamily::Path},
			{"movement", FmMobTraceFamily::Path},
			{"combat", FmMobTraceFamily::Combat},
			{"brain", FmMobTraceFamily::Brain},
			{"environment", FmMobTraceFamily::Environment},
			{"spawn", FmMobTraceFamily::Spawn},
			{"async", FmMobTraceFamily::Async},
			{"queue", FmMobTraceFamily::Async},
			{"other", FmMobTraceFamily::Other},
	};
	std::string canonical = trim(text);
	for (char &c : canonical) {
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	}
	for (const auto &[name, value] : names) {
		if (canonical == name) {
			*family = value;
			return true;
		}
	}
	return false;
}

} // namespace

bool fm_mob_trace_reserve_brain_capture()
{
	static std::atomic<unsigned int> captures{0};
	constexpr unsigned int DEFAULT_LIMIT = 1000;
	constexpr unsigned int MAX_LIMIT = 100000;
	unsigned int limit = DEFAULT_LIMIT;
	if (g_settings) {
		const s32 configured_limit = g_settings->getS32("fm_mob_brain_trace_limit");
		limit = static_cast<unsigned int>(
				std::clamp<s32>(configured_limit, 0, MAX_LIMIT));
	}
	unsigned int current = captures.load(std::memory_order_relaxed);
	while (current < limit) {
		if (captures.compare_exchange_weak(current, current + 1,
					std::memory_order_relaxed, std::memory_order_relaxed))
			return true;
	}
	return false;
}

const std::string &fm_mob_trace_session_id()
{
	static const std::string session_id = [] {
		std::ostringstream value;
		try {
			std::random_device random;
			value << std::hex << random() << random() << random() << random();
		} catch (...) {
			const auto ticks =
					std::chrono::steady_clock::now().time_since_epoch().count();
			value << std::hex << ticks << reinterpret_cast<std::uintptr_t>(&value);
		}
		return value.str();
	}();
	return session_id;
}

bool fm_mob_trace_family_by_name(const std::string &name, FmMobTraceFamily &family)
{
	return parseFamily(name, &family);
}

std::size_t fm_mob_trace_family_index(FmMobTraceFamily family)
{
	return static_cast<std::size_t>(family) <
						   static_cast<std::size_t>(FmMobTraceFamily::Count)
				   ? static_cast<std::size_t>(family)
				   : static_cast<std::size_t>(FmMobTraceFamily::Other);
}

const char *fm_mob_trace_family_name(FmMobTraceFamily family)
{
	static constexpr const char *names[] = {"lifecycle", "decision", "food", "birth",
			"path", "combat", "brain", "environment", "spawn", "async", "other"};
	return names[fm_mob_trace_family_index(family)];
}

FmMobTraceSelection::FmMobTraceSelection(const std::string &species,
		const std::string &guid, const std::string &region, const std::string &families) :
		m_species(species), m_guid(guid)
{
	if (m_species.size() > 256 || m_guid.size() > 64 || region.size() > 128 ||
			families.size() > 512) {
		*this = FmMobTraceSelection();
		m_valid = false;
		return;
	}
	std::string value = trim(region);
	if (!value.empty()) {
		long long coordinates[4];
		std::size_t begin = 0;
		for (std::size_t index = 0; index < 4; ++index) {
			const std::size_t comma = value.find(',', begin);
			if ((index < 3 && comma == std::string::npos) ||
					(index == 3 && comma != std::string::npos) ||
					!readInteger(value.substr(begin, comma - begin),
							index == 3 ? 0 : -30000, index == 3 ? 4096 : 30000,
							&coordinates[index])) {
				*this = FmMobTraceSelection();
				m_valid = false;
				return;
			}
			if (comma != std::string::npos)
				begin = comma + 1;
		}
		m_region_center = v3opos_t(static_cast<opos_t>(coordinates[0]) * BS,
				static_cast<opos_t>(coordinates[1]) * BS,
				static_cast<opos_t>(coordinates[2]) * BS);
		const double radius = static_cast<double>(coordinates[3]) * BS;
		m_region_radius_sq = radius * radius;
		m_has_region = true;
	}
	value = trim(families);
	if (!value.empty()) {
		if (value == "off" || value == "none") {
			m_families = 0;
		} else if (value != "all") {
			m_families = 0;
			std::size_t begin = 0;
			while (begin <= value.size()) {
				const std::size_t comma = value.find(',', begin);
				FmMobTraceFamily family;
				if (!parseFamily(value.substr(begin, comma - begin), &family)) {
					*this = FmMobTraceSelection();
					m_valid = false;
					return;
				}
				m_families |= 1u << fm_mob_trace_family_index(family);
				if (comma == std::string::npos)
					break;
				begin = comma + 1;
			}
		}
	}
}

FmMobTraceSelection FmMobTraceSelection::fromSettings()
{
	if (!g_settings)
		return FmMobTraceSelection();
	std::string species, guid, region, families;
	g_settings->getNoEx("fm_mob_log_species", species);
	g_settings->getNoEx("fm_mob_log_guid", guid);
	g_settings->getNoEx("fm_mob_log_region", region);
	g_settings->getNoEx("fm_mob_log_events", families);
	FmMobTraceSelection result(species, guid, region, families);
	static std::atomic<unsigned int> warned{0};
	if (!result.valid() && warned < 16) {
		++warned;
		warningstream << "[fm_mob] event=trace_filter_invalid reason=configuration"
					  << " fallback=all" << std::endl;
	}
	return result;
}

bool FmMobTraceSelection::accepts(FmMobTraceFamily family) const
{
	return family < FmMobTraceFamily::Count &&
		   (m_families & (1u << fm_mob_trace_family_index(family))) != 0;
}

bool FmMobTraceSelection::accepts(const std::string &species, const std::string &guid,
		const v3opos_t &position, FmMobTraceFamily family) const
{
	if (!m_valid)
		return true;
	if ((!m_species.empty() && species != m_species) ||
			(!m_guid.empty() && guid != m_guid) || !accepts(family))
		return false;
	if (!m_has_region)
		return true;
	if (!std::isfinite(position.X) || !std::isfinite(position.Y) ||
			!std::isfinite(position.Z))
		return false;
	const v3opos_t delta = position - m_region_center;
	return delta.getLengthSQ() <= m_region_radius_sq;
}
