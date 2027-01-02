// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "server/fm_mob_brain.h"
#include "server/fm_behavior_tree.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace fm_village_brain
{
// NPC schema 2 uses the existing fixed-point network dimensions, but has its
// own feature and action meanings. Its distinct file header prevents wildlife
// weights from being silently interpreted as resident behavior.
enum class Feature : std::uint8_t
{
	Health,
	Food,
	Fatigue,
	Threat,
	Cargo,
	Transfer,
	JobAvailable,
	QueuePressure,
	HomeDistance,
	TravelFailure,
	ActivityElapsed,
	CurrentActivityEligible
};
enum class Activity : std::uint8_t
{
	Rest,
	Work,
	Deliver,
	Eat,
	Sleep,
	Social
};

enum class JobCategory : std::uint8_t
{
	Farm,
	Build,
	Gather,
	Craft,
	Deliver,
	Visit,
	Other,
	Any
};

constexpr std::string_view job_category_name(JobCategory category)
{
	switch (category) {
	case JobCategory::Farm:
		return "farm";
	case JobCategory::Build:
		return "build";
	case JobCategory::Gather:
		return "gather";
	case JobCategory::Craft:
		return "craft";
	case JobCategory::Deliver:
		return "deliver";
	case JobCategory::Visit:
		return "visit";
	case JobCategory::Other:
		return "other";
	case JobCategory::Any:
		return "any";
	}
	return "other";
}

constexpr JobCategory job_category_for_kind(std::string_view kind)
{
	if (kind == "plant_crop" || kind == "plant_wheat" || kind == "prepare_soil" ||
			kind == "fetch_crop_seed" || kind == "fetch_wheat_seed" || kind == "replant")
		return JobCategory::Farm;
	if (kind == "build" || kind == "path_repair_fill")
		return JobCategory::Build;
	if (kind == "gather" || kind == "clear_water")
		return JobCategory::Gather;
	if (kind == "process" || kind == "cook" || kind == "return_fuel" ||
			kind == "fetch_tool")
		return JobCategory::Craft;
	if (kind == "deliver")
		return JobCategory::Deliver;
	if (kind == "visit")
		return JobCategory::Visit;
	return JobCategory::Other;
}

constexpr std::size_t JOB_OUTPUTS = 8;
constexpr std::size_t JOB_PARAMETERS = fm_mob_brain::parameter_count<JOB_OUTPUTS>;
constexpr std::size_t JOB_MODEL_SIZE = fm_mob_brain::HEADER_SIZE + JOB_PARAMETERS * 2;

struct JobModel
{
	std::uint32_t id = 0;
	fm_mob_brain::ParametersFor<JOB_OUTPUTS> parameters{};
};

inline bool encode_job_model(const JobModel &model, std::string &data)
{
	if (!fm_mob_brain::validNetwork<JOB_OUTPUTS>(model.parameters))
		return false;
	data.assign(JOB_MODEL_SIZE, '\0');
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	bytes[0] = 'F';
	bytes[1] = 'V';
	bytes[2] = 'N';
	bytes[3] = '2';
	writeU16(bytes + 4, 2);
	writeU16(bytes + 6, 3);
	writeU16(bytes + 8, 3);
	writeU16(bytes + 10, fm_mob_brain::INPUTS);
	writeU16(bytes + 12, fm_mob_brain::HIDDEN);
	writeU16(bytes + 14, JOB_OUTPUTS);
	writeU32(bytes + 16, fm_mob_brain::SCALE);
	writeU32(bytes + 20, model.id);
	for (std::size_t i = 0; i < JOB_PARAMETERS; ++i)
		writeS16(bytes + fm_mob_brain::HEADER_SIZE + i * 2, model.parameters[i]);
	return true;
}

inline bool decode_job_model(const std::string &data, JobModel &model)
{
	if (data.size() != JOB_MODEL_SIZE || data.compare(0, 4, "FVN2") != 0)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (readU16(bytes + 4) != 2 || readU16(bytes + 6) != 3 || readU16(bytes + 8) != 3 ||
			readU16(bytes + 10) != fm_mob_brain::INPUTS ||
			readU16(bytes + 12) != fm_mob_brain::HIDDEN ||
			readU16(bytes + 14) != JOB_OUTPUTS ||
			readU32(bytes + 16) != fm_mob_brain::SCALE)
		return false;
	JobModel candidate;
	candidate.id = readU32(bytes + 20);
	for (std::size_t i = 0; i < JOB_PARAMETERS; ++i)
		candidate.parameters[i] = readS16(bytes + fm_mob_brain::HEADER_SIZE + i * 2);
	if (!fm_mob_brain::validNetwork<JOB_OUTPUTS>(candidate.parameters))
		return false;
	model = candidate;
	return true;
}

constexpr std::string_view activity_name(Activity activity)
{
	switch (activity) {
	case Activity::Rest:
		return "rest";
	case Activity::Work:
		return "work";
	case Activity::Deliver:
		return "deliver";
	case Activity::Eat:
		return "eat";
	case Activity::Sleep:
		return "sleep";
	case Activity::Social:
		return "social";
	}
	return {};
}
enum class Mode : std::uint8_t
{
	Rules,
	Shadow,
	Active
};
enum class Mandatory : std::uint8_t
{
	None,
	Defense,
	Recovery,
	Transfer,
	LeasedJob,
	CarriedItem,
	CargoDelivery,
	QuarryReturn,
	Sleep,
	Wake
};

constexpr std::string_view mandatory_name(Mandatory mandatory)
{
	switch (mandatory) {
	case Mandatory::None:
		return "none";
	case Mandatory::Defense:
		return "defense";
	case Mandatory::Recovery:
		return "recovery";
	case Mandatory::Transfer:
		return "transfer";
	case Mandatory::LeasedJob:
		return "leased_job";
	case Mandatory::CarriedItem:
		return "carried_item";
	case Mandatory::CargoDelivery:
		return "cargo_delivery";
	case Mandatory::QuarryReturn:
		return "quarry_return";
	case Mandatory::Sleep:
		return "sleep";
	case Mandatory::Wake:
		return "wake";
	}
	return "none";
}

enum class TreeKind : std::uint8_t
{
	Villager,
	EarthCitizen,
	Farmer,
	Lumberjack,
	Guard,
	Builder,
	Miner,
	Gatherer
};

constexpr std::string_view tree_name(TreeKind kind)
{
	switch (kind) {
	case TreeKind::Villager:
		return "villager";
	case TreeKind::EarthCitizen:
		return "earth_citizen";
	case TreeKind::Farmer:
		return "farmer";
	case TreeKind::Lumberjack:
		return "lumberjack";
	case TreeKind::Guard:
		return "guard";
	case TreeKind::Builder:
		return "builder";
	case TreeKind::Miner:
		return "miner";
	case TreeKind::Gatherer:
		return "gatherer";
	}
	return "villager";
}

constexpr std::string_view job_category_representative(JobCategory category)
{
	switch (category) {
	case JobCategory::Farm:
		return "plant_crop";
	case JobCategory::Build:
		return "build";
	case JobCategory::Gather:
		return "gather";
	case JobCategory::Craft:
		return "process";
	case JobCategory::Deliver:
		return "deliver";
	case JobCategory::Visit:
		return "visit";
	case JobCategory::Other:
		return "unknown";
	case JobCategory::Any:
		return "";
	}
	return "unknown";
}

// Build the selected role's job-category tree using the same native claim
// ranking as the village scheduler. The caller supplies that policy so the
// brain module owns ordering and dispatch without duplicating role priorities.
template <typename Rank>
std::array<JobCategory, JOB_OUTPUTS> job_category_tree(TreeKind tree, Rank &&rank)
{
	std::array<JobCategory, JOB_OUTPUTS> leaves{};
	for (std::size_t i = 0; i < leaves.size(); ++i)
		leaves[i] = static_cast<JobCategory>(i);
	std::stable_sort(leaves.begin(), leaves.end(), [&](JobCategory lhs, JobCategory rhs) {
		return rank(tree, job_category_representative(lhs)) <
			   rank(tree, job_category_representative(rhs));
	});
	return leaves;
}

template <typename Rank>
std::int16_t job_category_base_score(TreeKind tree, JobCategory category, Rank &&rank)
{
	if (category == JobCategory::Any)
		return 0;
	const int priority = rank(tree, job_category_representative(category));
	return static_cast<std::int16_t>(std::max(0, 204 - priority * 10));
}

template <typename Rank, typename Execute>
bool tick_job_category_tree(TreeKind tree, JobCategory selected, std::uint32_t eligible,
		Rank &&rank, Execute &&execute)
{
	const auto leaves = job_category_tree(tree, std::forward<Rank>(rank));
	return fm_behavior_tree::tick_selector(
			leaves,
			[&](JobCategory leaf) {
				return leaf == selected &&
					   (eligible & (1u << static_cast<unsigned int>(leaf)));
			},
			std::forward<Execute>(execute));
}

constexpr Mandatory mandatory_activity(
		bool transfer, bool carried_item, bool cargo, bool quarry_return)
{
	if (transfer)
		return Mandatory::Transfer;
	if (carried_item)
		return Mandatory::CarriedItem;
	if (cargo)
		return Mandatory::CargoDelivery;
	if (quarry_return)
		return Mandatory::QuarryReturn;
	return Mandatory::None;
}

struct CitizenCalendar
{
	int weekday = 0;
	bool weekend_day = false;
	bool market_workday = false;
	bool market_shopping_day = false;
};

struct VisitWindow
{
	double start = 0.0;
	double end = 0.0;
};

inline bool earth_citizen_venue_open(
		std::string_view schedule, int day, double timeofday, int weekday_origin)
{
	if (schedule.empty())
		return true;
	if (schedule.size() > 128 || weekday_origin < 0 || weekday_origin > 6)
		return true;
	const int weekday = ((day % 7 + weekday_origin) % 7 + 7) % 7;
	constexpr std::array<std::string_view, 7> day_names = {
			"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
	const auto trim = [](std::string_view value) {
		while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())))
			value.remove_prefix(1);
		while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())))
			value.remove_suffix(1);
		return value;
	};
	const auto parse_day = [&](std::string_view value) {
		for (std::size_t i = 0; i < day_names.size(); ++i) {
			if (value == day_names[i])
				return static_cast<int>(i);
		}
		return -1;
	};
	const auto parse_minute = [](std::string_view value, int &minute) {
		const auto colon = value.find(':');
		if (colon == std::string_view::npos || colon == 0 || colon > 2 ||
				value.size() - colon - 1 != 2)
			return false;
		int hour = 0;
		int mins = 0;
		for (char c : value.substr(0, colon)) {
			if (c < '0' || c > '9')
				return false;
			hour = hour * 10 + c - '0';
		}
		for (char c : value.substr(colon + 1)) {
			if (c < '0' || c > '9')
				return false;
			mins = mins * 10 + c - '0';
		}
		if (hour > 24 || mins > 59 || (hour == 24 && mins != 0))
			return false;
		minute = hour * 60 + mins;
		return true;
	};
	bool parsed_any = false;
	bool has_decision = false;
	bool decision = false;
	std::size_t rule_start = 0;
	while (rule_start < schedule.size()) {
		const auto separator = schedule.find(';', rule_start);
		const auto rule_end =
				separator == std::string_view::npos ? schedule.size() : separator;
		const auto rule = trim(schedule.substr(rule_start, rule_end - rule_start));
		if (rule == "24/7") {
			parsed_any = true;
			has_decision = true;
			decision = true;
		} else if (!rule.empty()) {
			std::array<bool, 7> days{};
			std::string_view hours;
			std::string_view status;
			std::string day_spec;
			std::size_t token_start = 0;
			while (token_start < rule.size()) {
				while (token_start < rule.size() &&
						std::isspace(static_cast<unsigned char>(rule[token_start])))
					++token_start;
				const auto token_end = rule.find_first_of(" \t\r\n", token_start);
				const auto end =
						token_end == std::string_view::npos ? rule.size() : token_end;
				const auto token = rule.substr(token_start, end - token_start);
				if (token.find_first_of("0123456789") != std::string_view::npos)
					hours = token;
				else if (token == "off" || token == "closed" || token == "open")
					status = token;
				else {
					if (!day_spec.empty())
						day_spec.push_back(' ');
					day_spec.append(token);
				}
				token_start = end;
			}
			bool valid_days = true;
			if (day_spec.empty()) {
				days.fill(true);
			} else {
				std::size_t item_start = 0;
				while (item_start < day_spec.size()) {
					while (item_start < day_spec.size() &&
							(day_spec[item_start] == ',' ||
									std::isspace(static_cast<unsigned char>(
											day_spec[item_start]))))
						++item_start;
					if (item_start == day_spec.size())
						break;
					const auto item_end = day_spec.find_first_of(", ", item_start);
					const auto end =
							item_end == std::string::npos ? day_spec.size() : item_end;
					const std::string_view item(
							day_spec.data() + item_start, end - item_start);
					const auto dash = item.find('-');
					const int first = parse_day(
							dash == std::string_view::npos ? item : item.substr(0, dash));
					const int last = parse_day(dash == std::string_view::npos
													   ? item
													   : item.substr(dash + 1));
					if (first < 0 || last < 0) {
						valid_days = false;
						break;
					}
					for (int current = first;; current = (current + 1) % 7) {
						days[current] = true;
						if (current == last)
							break;
					}
					item_start = end;
				}
			}
			bool valid_hours = true;
			bool is_open = false;
			if (!hours.empty()) {
				std::size_t range_start = 0;
				while (range_start < hours.size()) {
					const auto comma = hours.find(',', range_start);
					const auto end =
							comma == std::string_view::npos ? hours.size() : comma;
					const auto range = hours.substr(range_start, end - range_start);
					if (range.empty()) {
						range_start = end + 1;
						continue;
					}
					const auto hyphen = range.find('-');
					int start_minute = 0;
					int end_minute = 0;
					if (hyphen == std::string_view::npos ||
							!parse_minute(range.substr(0, hyphen), start_minute) ||
							!parse_minute(range.substr(hyphen + 1), end_minute)) {
						valid_hours = false;
						break;
					}
					const double minute = timeofday * 1440.0;
					if (end_minute > start_minute && days[weekday] &&
							minute >= start_minute && minute < end_minute)
						is_open = true;
					else if (end_minute < start_minute) {
						const int previous_day = (weekday + 6) % 7;
						if ((days[weekday] && minute >= start_minute) ||
								(days[previous_day] && minute < end_minute))
							is_open = true;
					}
					range_start = end + 1;
				}
			}
			const bool recognized_status =
					status == "off" || status == "closed" || status == "open";
			if (valid_days && (recognized_status || (!hours.empty() && valid_hours))) {
				parsed_any = true;
				if ((status == "off" || status == "closed") && days[weekday]) {
					has_decision = true;
					decision = false;
				} else if (status == "open" && days[weekday]) {
					has_decision = true;
					decision = true;
				} else if (status.empty() && !hours.empty() && is_open) {
					has_decision = true;
					decision = true;
				}
			}
		}
		if (rule_end == schedule.size())
			break;
		rule_start = rule_end + 1;
	}
	return !parsed_any || (has_decision && decision);
}

inline std::uint32_t citizen_key_hash(std::uint32_t hash, std::string_view key)
{
	constexpr std::uint64_t modulus = 2147483647;
	for (const unsigned char byte : key)
		hash = static_cast<std::uint32_t>(
				(static_cast<std::uint64_t>(hash) * 131 + byte) % modulus);
	return hash;
}

inline double earth_citizen_work_start(
		int day, std::string_view home_key, unsigned int stagger_minutes)
{
	constexpr std::int64_t modulus = 2147483647;
	const auto day_hash = static_cast<std::uint32_t>(
			((static_cast<std::int64_t>(day) + 1) % modulus + modulus) % modulus);
	const auto hash = citizen_key_hash(day_hash, home_key);
	const unsigned int stagger_seconds = stagger_minutes * 60;
	const unsigned int delay_seconds =
			stagger_minutes == 0 ? 0 : hash % (stagger_seconds + 1);
	return 0.333333 + delay_seconds / 86400.0;
}

inline VisitWindow earth_citizen_visit_window(bool weekend, int day,
		std::string_view home_key, std::string_view route_key,
		std::string_view friend_key = {})
{
	constexpr std::uint64_t modulus = 2147483647;
	const auto positive_mod = [](std::int64_t value) {
		constexpr std::int64_t mod = 2147483647;
		return static_cast<std::uint32_t>((value % mod + mod) % mod);
	};
	std::uint32_t hash = positive_mod((static_cast<std::int64_t>(day) + 1) * 131);
	if (weekend && !friend_key.empty()) {
		std::string group;
		group.reserve(home_key.size() + friend_key.size() + 1);
		if (home_key < friend_key) {
			group.append(home_key).push_back('|');
			group.append(friend_key);
		} else {
			group.append(friend_key).push_back('|');
			group.append(home_key);
		}
		hash = citizen_key_hash(hash, group);
	} else {
		if (weekend)
			hash = static_cast<std::uint32_t>(
					(hash + citizen_key_hash(0, home_key) % 4) % modulus);
		if (!weekend)
			hash = citizen_key_hash(hash, home_key);
		hash = citizen_key_hash(hash, route_key);
	}
	if (weekend) {
		const double start = 0.375 + (hash % 121) / 1440.0;
		return {start, start + 0.125};
	}
	const double start = 0.333333 + (hash % 61) / 1440.0;
	return {start, start + 105.0 / 1440.0};
}

inline CitizenCalendar earth_citizen_calendar(int day, int weekday_origin, int market_day,
		unsigned int weekend_mask, int workplace_kind, bool weekend_schedule)
{
	const int weekday = ((day % 7 + weekday_origin) % 7 + 7) % 7;
	return {weekday, (weekend_mask & (1u << weekday)) != 0,
			workplace_kind == 7 && weekday == market_day,
			weekend_schedule && weekday == market_day && workplace_kind != 7};
}

enum class EarthMobSchedule : std::uint8_t
{
	Home,
	Day,
	Weekend
};

struct EarthMobScheduleState
{
	EarthMobSchedule schedule = EarthMobSchedule::Home;
	int roam_radius = 0;
	bool rain_shelter = false;
};

inline EarthMobScheduleState earth_mob_schedule_state(int day, double timeofday,
		int weekday_origin, unsigned int weekend_mask, bool schedule_enabled,
		bool rain_shelter)
{
	if (rain_shelter)
		return {EarthMobSchedule::Home, 0, true};
	if (!schedule_enabled)
		return {EarthMobSchedule::Day, 9, false};
	if (!std::isfinite(timeofday) || weekday_origin < 0 || weekday_origin > 6 ||
			weekend_mask > 127)
		return {};
	const int weekday = ((day % 7 + weekday_origin) % 7 + 7) % 7;
	const bool weekend = (weekend_mask & (1u << weekday)) != 0;
	const double start_time = weekend ? 0.333 : 0.25;
	const double end_time = weekend ? 0.708 : 0.75;
	if (timeofday < start_time || timeofday >= end_time)
		return {};
	return {weekend ? EarthMobSchedule::Weekend : EarthMobSchedule::Day, weekend ? 6 : 9,
			false};
}

inline bool earth_citizen_work_open(int day, double timeofday, int weekday_origin,
		int market_day, unsigned int weekend_mask, int workplace_kind, bool evening_shift,
		bool home_schedule, bool day_schedule, bool weekend_schedule, bool rain_shelter,
		double work_start, bool schedule_enabled, bool workplaces_enabled)
{
	if (!schedule_enabled || !workplaces_enabled || !std::isfinite(timeofday) ||
			!std::isfinite(work_start))
		return false;
	const auto calendar = earth_citizen_calendar(day, weekday_origin, market_day,
			weekend_mask, workplace_kind, weekend_schedule);
	const bool market_shift = calendar.market_workday && !home_schedule &&
							  timeofday >= work_start && timeofday < 0.541667;
	const bool evening = evening_shift && !calendar.weekend_day && !rain_shelter &&
						 !weekend_schedule && timeofday >= 0.666667 &&
						 timeofday < 0.916667;
	const bool farm_shift = workplace_kind == 9 && !home_schedule &&
							!calendar.weekend_day && timeofday >= 0.25 &&
							timeofday < 0.75;
	const bool day_shift = day_schedule && workplace_kind != 7 &&
						   timeofday >= work_start && timeofday < 0.666667;
	return market_shift || evening || farm_shift || day_shift;
}

struct MealWindows
{
	bool breakfast = false;
	bool lunch = false;
	bool dinner = false;
	const char *current_slot = "dinner";
	bool meal_due = false;
	bool early_meal = false;
};

struct MealNeeds
{
	bool lunch = false;
	bool dinner = false;
	bool emergency = false;
};

inline MealWindows earth_citizen_meal_windows(double timeofday, bool low_satiety = false)
{
	if (!std::isfinite(timeofday))
		return {};
	const bool breakfast = timeofday >= 0.22 && timeofday < 0.27;
	const bool lunch = timeofday >= 0.45 && timeofday < 0.55;
	const bool dinner = timeofday >= 0.75 && timeofday < 0.82;
	return {breakfast, lunch, dinner,
			timeofday < 0.45   ? "breakfast"
			: timeofday < 0.75 ? "lunch"
							   : "dinner",
			breakfast || lunch || dinner || low_satiety,
			low_satiety && !breakfast && !lunch && !dinner};
}

inline MealNeeds earth_citizen_meal_needs(double timeofday, double hunger,
		bool meals_enabled, bool weekend_day, bool evening_shift, bool lunch_available,
		bool dinner_available, bool emergency_available, bool social_visit,
		bool workplace_assigned, bool weekend_venue_assigned, bool meal_venue_assigned,
		double meal_limit, double emergency_limit)
{
	const auto windows = earth_citizen_meal_windows(timeofday);
	if (!meals_enabled || !std::isfinite(hunger))
		return {};
	return {windows.lunch && hunger <= meal_limit && !lunch_available,
			windows.dinner && !weekend_day && evening_shift && hunger <= meal_limit &&
					!dinner_available,
			!windows.breakfast && !windows.lunch && !windows.dinner &&
					hunger <= emergency_limit && !emergency_available && !social_visit &&
					(!workplace_assigned || evening_shift) && !weekend_venue_assigned &&
					!meal_venue_assigned};
}

inline constexpr std::int16_t ACTIVITY_SWITCH_MARGIN =
		static_cast<std::int16_t>(fm_mob_brain::SCALE / 32);

struct TreeDefinition
{
	TreeKind kind;
	std::array<Activity, 6> leaves;
	std::uint32_t eligible_activities;
	std::uint32_t mandatory_activities;
	std::int16_t work_base_score;
	std::int16_t rest_base_score;
	std::uint32_t rest_hold_seconds;
	float rest_threshold;
};

class ActivityTimingBook
{
public:
	enum class Gate : std::uint8_t
	{
		Evaluate,
		Work,
		Rest,
		Sleep
	};

	Gate begin(const std::string &identity, std::chrono::steady_clock::time_point now)
	{
		Resident &resident = getOrCreate(identity, now);
		if (!resident.has_started) {
			resident.activity_started = now;
			resident.last_update = now;
			resident.has_started = true;
		} else if (now >= resident.last_update) {
			const auto elapsed_seconds = [](auto elapsed) {
				return std::chrono::duration<float>(elapsed).count();
			};
			if (resident.has_activity &&
					(resident.current_activity == Activity::Rest ||
							resident.current_activity == Activity::Sleep)) {
				const auto rest_end =
						std::clamp(resident.rest_until, resident.last_update, now);
				const float rest_elapsed =
						elapsed_seconds(rest_end - resident.last_update);
				resident.work_load_seconds =
						std::max(0.0f, resident.work_load_seconds - rest_elapsed);
			} else if (resident.work_tracking) {
				const float elapsed = elapsed_seconds(now - resident.last_update);
				resident.work_load_seconds =
						std::min(600.0f, resident.work_load_seconds + elapsed);
			}
			resident.last_update = now;
		}
		resident.last_seen = now;
		if (resident.has_activity && resident.current_activity == Activity::Rest &&
				now < resident.rest_until)
			return Gate::Rest;
		if (resident.has_activity && resident.current_activity == Activity::Sleep &&
				now < resident.rest_until)
			return Gate::Sleep;
		if (resident.has_activity &&
				(resident.current_activity == Activity::Rest ||
						resident.current_activity == Activity::Sleep)) {
			resident.current_activity = Activity::Work;
			resident.activity_started = resident.rest_until;
		} else if (resident.has_activity &&
				   (resident.current_activity == Activity::Eat ||
						   resident.current_activity == Activity::Deliver)) {
			resident.current_activity = Activity::Work;
			resident.activity_started = now;
		}
		return now < resident.next_check ? Gate::Work : Gate::Evaluate;
	}

	void observeMandatory(const std::string &identity,
			std::chrono::steady_clock::time_point now, Activity activity)
	{
		begin(identity, now);
		const auto found = m_residents.find(identity);
		if (found == m_residents.end())
			return;
		Resident &resident = found->second;
		if (!resident.has_activity || resident.current_activity != activity)
			resident.activity_started = now;
		resident.current_activity = activity;
		resident.has_activity = true;
		resident.work_tracking =
				activity == Activity::Work || activity == Activity::Deliver;
		resident.last_update = now;
		if (activity != Activity::Rest && activity != Activity::Sleep)
			resident.rest_until = now;
	}

	void finish(const std::string &identity, std::chrono::steady_clock::time_point now,
			Activity selected, std::chrono::seconds rest_hold)
	{
		const auto found = m_residents.find(identity);
		if (found == m_residents.end())
			return;
		found->second.next_check = now + std::chrono::seconds(30);
		found->second.current_activity = selected;
		found->second.activity_started = now;
		found->second.has_activity = true;
		found->second.work_tracking =
				selected == Activity::Work || selected == Activity::Deliver;
		if (selected == Activity::Rest || selected == Activity::Sleep)
			found->second.rest_until = now + rest_hold;
		else
			found->second.rest_until = now;
	}

	void defer(const std::string &identity, std::chrono::steady_clock::time_point now)
	{
		const auto found = m_residents.find(identity);
		if (found == m_residents.end())
			return;
		found->second.next_check = now + std::chrono::seconds(30);
		found->second.last_update = now;
		found->second.work_tracking = false;
	}

	int current(const std::string &identity) const
	{
		const auto found = m_residents.find(identity);
		return found == m_residents.end() || !found->second.has_activity
					   ? -1
					   : static_cast<int>(found->second.current_activity);
	}

	bool jobChoiceDue(const std::string &identity,
			std::chrono::steady_clock::time_point now, std::uint32_t eligible) const
	{
		const auto found = m_residents.find(identity);
		if (found == m_residents.end() || now >= found->second.next_job_check)
			return true;
		const int category = found->second.job_category;
		return found->second.job_choice_committed && category >= 0 &&
			   category < static_cast<int>(JobCategory::Any) &&
			   !(eligible & (1u << static_cast<unsigned int>(category)));
	}

	int jobCategory(const std::string &identity) const
	{
		const auto found = m_residents.find(identity);
		return found == m_residents.end() ? -1 : found->second.job_category;
	}

	std::optional<bool> neuralMealChoice(
			const std::string &identity, int day, int slot) const
	{
		const auto found = m_residents.find(identity);
		if (found == m_residents.end() || !found->second.has_neural_meal_choice ||
				found->second.neural_meal_day != day ||
				found->second.neural_meal_slot != slot)
			return std::nullopt;
		return found->second.neural_meal_selected;
	}

	void setNeuralMealChoice(const std::string &identity, int day, int slot,
			bool selected, std::chrono::steady_clock::time_point now)
	{
		if (identity.empty())
			return;
		auto &resident = getOrCreate(identity, now);
		resident.neural_meal_day = day;
		resident.neural_meal_slot = slot;
		resident.neural_meal_selected = selected;
		resident.has_neural_meal_choice = true;
	}

	std::optional<bool> neuralSocialChoice(const std::string &identity, int day) const
	{
		const auto found = m_residents.find(identity);
		if (found == m_residents.end() || !found->second.has_neural_social_choice ||
				found->second.neural_social_day != day)
			return std::nullopt;
		return found->second.neural_social_selected;
	}

	void setNeuralSocialChoice(const std::string &identity, int day, bool selected,
			std::chrono::steady_clock::time_point now)
	{
		if (identity.empty())
			return;
		auto &resident = getOrCreate(identity, now);
		resident.neural_social_day = day;
		resident.neural_social_selected = selected;
		resident.has_neural_social_choice = true;
	}

	bool jobChoiceCommitted(const std::string &identity) const
	{
		const auto found = m_residents.find(identity);
		return found != m_residents.end() && found->second.job_choice_committed;
	}

	void finishJobChoice(const std::string &identity,
			std::chrono::steady_clock::time_point now, int category, bool committed)
	{
		if (identity.empty())
			return;
		auto &resident = getOrCreate(identity, now);
		resident.next_job_check = now + std::chrono::seconds(30);
		resident.job_category = category;
		resident.job_choice_committed = committed;
	}

	float activityElapsed(
			const std::string &identity, std::chrono::steady_clock::time_point now) const
	{
		const auto found = m_residents.find(identity);
		if (found == m_residents.end() || !found->second.has_activity ||
				now <= found->second.activity_started)
			return 0.0f;
		return std::chrono::duration<float>(now - found->second.activity_started).count();
	}

	float workLoad(const std::string &identity) const
	{
		const auto found = m_residents.find(identity);
		return found == m_residents.end()
					   ? 0.0f
					   : std::clamp(found->second.work_load_seconds / 600.0f, 0.0f, 1.0f);
	}

	bool shouldReport(const std::string &identity,
			std::chrono::steady_clock::time_point now, bool neural_valid)
	{
		if (!neural_valid)
			return false;
		const auto found = m_residents.find(identity);
		if (found == m_residents.end())
			return true;
		if (now < found->second.next_log)
			return false;
		found->second.next_log = now + std::chrono::seconds(60);
		return true;
	}

	bool shouldReportActivity(
			const std::string &identity, std::chrono::steady_clock::time_point now)
	{
		if (identity.empty())
			return false;
		auto &resident = getOrCreate(identity, now);
		if (now < resident.next_activity_log)
			return false;
		resident.next_activity_log = now + std::chrono::seconds(30);
		return true;
	}

private:
	struct Resident
	{
		std::chrono::steady_clock::time_point next_check{};
		std::chrono::steady_clock::time_point rest_until{};
		std::chrono::steady_clock::time_point next_log{};
		std::chrono::steady_clock::time_point next_activity_log{};
		std::chrono::steady_clock::time_point next_job_check{};
		std::chrono::steady_clock::time_point last_seen{};
		std::chrono::steady_clock::time_point activity_started{};
		std::chrono::steady_clock::time_point last_update{};
		std::list<std::string>::iterator lru_position;
		int neural_meal_day = -1;
		int neural_meal_slot = -1;
		int neural_social_day = -1;
		Activity current_activity = Activity::Work;
		int job_category = -1;
		bool job_choice_committed = false;
		float work_load_seconds = 0.0f;
		bool has_started = false;
		bool has_activity = false;
		bool work_tracking = false;
		bool has_neural_meal_choice = false;
		bool neural_meal_selected = false;
		bool has_neural_social_choice = false;
		bool neural_social_selected = false;
	};

	Resident &getOrCreate(
			const std::string &identity, std::chrono::steady_clock::time_point now)
	{
		auto found = m_residents.find(identity);
		if (found != m_residents.end()) {
			m_lru.splice(m_lru.end(), m_lru, found->second.lru_position);
			found->second.lru_position = std::prev(m_lru.end());
			found->second.last_seen = now;
			return found->second;
		}

		constexpr std::size_t MAX_RESIDENTS = 4096;
		if (m_residents.size() >= MAX_RESIDENTS) {
			const std::string oldest = m_lru.front();
			m_lru.pop_front();
			m_residents.erase(oldest);
		}
		m_lru.push_back(identity);
		Resident resident;
		resident.lru_position = std::prev(m_lru.end());
		resident.last_seen = now;
		return m_residents.emplace(identity, std::move(resident)).first->second;
	}

	std::list<std::string> m_lru;
	std::unordered_map<std::string, Resident> m_residents;
};

// NPC types share the versioned activity vocabulary and neural scorer, while
// their trees retain separate leaf ordering and therefore separate policy
// structure. Additional activities enter the eligible mask only after their
// action executors are native and can honor the same safety checks.
constexpr TreeDefinition activity_tree(TreeKind kind)
{
	if (kind == TreeKind::EarthCitizen) {
		return {kind,
				{Activity::Sleep, Activity::Eat, Activity::Social, Activity::Work,
						Activity::Rest, Activity::Deliver},
				(1u << static_cast<unsigned int>(Activity::Rest)) |
						(1u << static_cast<unsigned int>(Activity::Work)) |
						(1u << static_cast<unsigned int>(Activity::Sleep)),
				(1u << static_cast<unsigned int>(Activity::Work)) |
						(1u << static_cast<unsigned int>(Activity::Sleep)),
				static_cast<std::int16_t>(fm_mob_brain::SCALE * 0.65),
				static_cast<std::int16_t>(fm_mob_brain::SCALE * 0.55), 60, 0.80f};
	}
	std::array<Activity, 6> leaves{Activity::Rest, Activity::Work, Activity::Deliver,
			Activity::Eat, Activity::Sleep, Activity::Social};
	switch (kind) {
	case TreeKind::Farmer:
		leaves = {Activity::Work, Activity::Rest, Activity::Deliver, Activity::Eat,
				Activity::Sleep, Activity::Social};
		break;
	case TreeKind::Lumberjack:
		leaves = {Activity::Work, Activity::Deliver, Activity::Rest, Activity::Sleep,
				Activity::Eat, Activity::Social};
		break;
	case TreeKind::Guard:
		leaves = {Activity::Rest, Activity::Deliver, Activity::Work, Activity::Sleep,
				Activity::Eat, Activity::Social};
		break;
	case TreeKind::Builder:
		leaves = {Activity::Work, Activity::Deliver, Activity::Eat, Activity::Rest,
				Activity::Sleep, Activity::Social};
		break;
	case TreeKind::Miner:
		leaves = {Activity::Rest, Activity::Deliver, Activity::Sleep, Activity::Work,
				Activity::Social, Activity::Eat};
		break;
	case TreeKind::Gatherer:
		leaves = {Activity::Deliver, Activity::Rest, Activity::Work, Activity::Eat,
				Activity::Sleep, Activity::Social};
		break;
	case TreeKind::Villager:
	case TreeKind::EarthCitizen:
		break;
	}
	return {kind, leaves,
			(1u << static_cast<unsigned int>(Activity::Rest)) |
					(1u << static_cast<unsigned int>(Activity::Work)),
			(1u << static_cast<unsigned int>(Activity::Work)) |
					(1u << static_cast<unsigned int>(Activity::Deliver)),
			static_cast<std::int16_t>(fm_mob_brain::SCALE * 0.60),
			static_cast<std::int16_t>(fm_mob_brain::SCALE * 0.55), 60, 0.75f};
}

constexpr std::uint32_t eligible_activity_mask(const TreeDefinition &tree)
{
	std::uint32_t mask = tree.eligible_activities;
	if (tree.kind == TreeKind::EarthCitizen) {
		mask |= 1u << static_cast<unsigned int>(Activity::Social);
		mask |= 1u << static_cast<unsigned int>(Activity::Eat);
	}
	return mask;
}

constexpr bool valid_activity_tree(const TreeDefinition &tree)
{
	std::uint32_t leaves = 0;
	for (const Activity activity : tree.leaves) {
		const auto bit = 1u << static_cast<unsigned int>(activity);
		if (leaves & bit)
			return false;
		leaves |= bit;
	}
	return ((tree.eligible_activities | tree.mandatory_activities) & ~leaves) == 0 &&
		   tree.work_base_score >= 0 && tree.work_base_score <= fm_mob_brain::SCALE &&
		   tree.rest_base_score >= 0 && tree.rest_base_score <= fm_mob_brain::SCALE &&
		   tree.rest_hold_seconds > 0 && tree.rest_threshold > 0.0f &&
		   tree.rest_threshold <= 1.0f;
}

constexpr std::int16_t activity_priority_bias(
		const TreeDefinition &tree, Activity activity)
{
	for (std::size_t i = 0; i < tree.leaves.size(); ++i) {
		if (tree.leaves[i] == activity)
			return static_cast<std::int16_t>(
					(tree.leaves.size() - i - 1) * (fm_mob_brain::SCALE / 100));
	}
	return 0;
}

constexpr bool valid_activity_scores(const TreeDefinition &tree)
{
	for (const Activity activity : tree.leaves) {
		const auto bias = activity_priority_bias(tree, activity);
		const int base = activity == Activity::Work	  ? tree.work_base_score
						 : activity == Activity::Rest ? tree.rest_base_score
													  : 0;
		if (bias < 0 || bias > fm_mob_brain::SCALE / 20 || base + bias < 0 ||
				base + bias > fm_mob_brain::SCALE)
			return false;
	}
	return true;
}

constexpr bool same_activity_policy(const TreeDefinition &lhs, const TreeDefinition &rhs)
{
	return lhs.work_base_score + activity_priority_bias(lhs, Activity::Work) ==
				   rhs.work_base_score + activity_priority_bias(rhs, Activity::Work) &&
		   lhs.rest_base_score + activity_priority_bias(lhs, Activity::Rest) ==
				   rhs.rest_base_score + activity_priority_bias(rhs, Activity::Rest);
}

static_assert(static_cast<unsigned int>(Activity::Social) + 1 == fm_mob_brain::OUTPUTS);
static_assert(valid_activity_tree(activity_tree(TreeKind::Villager)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Villager)));
static_assert(valid_activity_tree(activity_tree(TreeKind::EarthCitizen)));
static_assert(valid_activity_scores(activity_tree(TreeKind::EarthCitizen)));
static_assert(valid_activity_tree(activity_tree(TreeKind::Farmer)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Farmer)));
static_assert(valid_activity_tree(activity_tree(TreeKind::Lumberjack)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Lumberjack)));
static_assert(valid_activity_tree(activity_tree(TreeKind::Guard)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Guard)));
static_assert(valid_activity_tree(activity_tree(TreeKind::Builder)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Builder)));
static_assert(valid_activity_tree(activity_tree(TreeKind::Miner)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Miner)));
static_assert(valid_activity_tree(activity_tree(TreeKind::Gatherer)));
static_assert(valid_activity_scores(activity_tree(TreeKind::Gatherer)));
static_assert(activity_priority_bias(activity_tree(TreeKind::Villager), Activity::Rest) >
			  activity_priority_bias(activity_tree(TreeKind::Villager), Activity::Work));
static_assert(
		activity_priority_bias(activity_tree(TreeKind::EarthCitizen), Activity::Work) >
		activity_priority_bias(activity_tree(TreeKind::EarthCitizen), Activity::Rest));
static_assert(activity_priority_bias(activity_tree(TreeKind::Farmer), Activity::Work) >
			  activity_priority_bias(activity_tree(TreeKind::Farmer), Activity::Rest));
static_assert(
		activity_priority_bias(activity_tree(TreeKind::Lumberjack), Activity::Deliver) >
		activity_priority_bias(activity_tree(TreeKind::Lumberjack), Activity::Rest));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Villager), activity_tree(TreeKind::Farmer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Villager), activity_tree(TreeKind::Lumberjack)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Villager), activity_tree(TreeKind::Guard)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Villager), activity_tree(TreeKind::Builder)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Villager), activity_tree(TreeKind::Miner)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Villager), activity_tree(TreeKind::Gatherer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Farmer), activity_tree(TreeKind::Lumberjack)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Farmer), activity_tree(TreeKind::Guard)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Farmer), activity_tree(TreeKind::Builder)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Farmer), activity_tree(TreeKind::Miner)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Farmer), activity_tree(TreeKind::Gatherer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Lumberjack), activity_tree(TreeKind::Guard)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Lumberjack), activity_tree(TreeKind::Builder)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Lumberjack), activity_tree(TreeKind::Miner)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Lumberjack), activity_tree(TreeKind::Gatherer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Guard), activity_tree(TreeKind::Builder)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Guard), activity_tree(TreeKind::Miner)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Guard), activity_tree(TreeKind::Gatherer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Builder), activity_tree(TreeKind::Miner)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Builder), activity_tree(TreeKind::Gatherer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::Miner), activity_tree(TreeKind::Gatherer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Villager)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Farmer)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Lumberjack)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Guard)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Builder)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Miner)));
static_assert(!same_activity_policy(
		activity_tree(TreeKind::EarthCitizen), activity_tree(TreeKind::Gatherer)));

template <typename Execute>
bool tick_activity_tree(const TreeDefinition &tree, Activity selected,
		std::uint32_t eligible, bool mandatory, Execute &&execute)
{
	const std::uint32_t tree_mask =
			mandatory ? tree.mandatory_activities : eligible_activity_mask(tree);
	return fm_behavior_tree::tick_selector(
			tree.leaves,
			[&](Activity leaf) {
				const auto bit = 1u << static_cast<unsigned int>(leaf);
				return leaf == selected && (eligible & tree_mask & bit);
			},
			std::forward<Execute>(execute));
}

struct Model
{
	fm_mob_brain::Model network;
};

inline bool encode(const Model &model, std::string &data)
{
	if (!fm_mob_brain::encode(model.network, data))
		return false;
	data.replace(0, 4, "FVN1");
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	writeU16(bytes + 6, 2);
	writeU16(bytes + 8, 2);
	return true;
}

inline bool decode(const std::string &data, Model &model)
{
	if (data.size() != fm_mob_brain::MODEL_SIZE || data.compare(0, 4, "FVN1") != 0)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (readU16(bytes + 6) != 2 || readU16(bytes + 8) != 2)
		return false;
	std::string converted = data;
	converted.replace(0, 4, "FMB1");
	auto *converted_bytes = reinterpret_cast<u8 *>(converted.data());
	writeU16(converted_bytes + 6, 1);
	writeU16(converted_bytes + 8, 1);
	Model candidate;
	if (!fm_mob_brain::decode(converted, candidate.network))
		return false;
	model = std::move(candidate);
	return true;
}

struct Decision
{
	Mandatory mandatory = Mandatory::None;
	int selected = -1;
	int proposed = -1;
	bool neural_valid = false;
};

inline fm_mob_brain::Snapshot make_snapshot(const TreeDefinition &definition, double jobs,
		float health_fraction, float satiety_fraction, float work_load,
		float activity_elapsed, int current_activity, bool threat_present,
		bool travel_failure, float home_distance, bool cargo_present,
		bool transfer_present, bool sleep_available = true, bool social_available = false,
		bool eat_available = false)
{
	fm_mob_brain::Snapshot snapshot;
	const TreeKind tree = definition.kind;
	using fm_mob_brain::SCALE;
	const int work = static_cast<int>(Activity::Work);
	const int rest = static_cast<int>(Activity::Rest);
	const auto q = [](float value) {
		if (!std::isfinite(value))
			return static_cast<std::int16_t>(0);
		return static_cast<std::int16_t>(
				std::lround(std::clamp(value, 0.0f, 1.0f) * fm_mob_brain::SCALE));
	};
	// Work means "continue the villager scheduler" here; with an empty queue
	// Lua may still plan idle gathering or other village work.
	snapshot.eligible = eligible_activity_mask(definition);
	if (work_load >= definition.rest_threshold)
		snapshot.eligible &= ~(1u << work);
	if (tree == TreeKind::EarthCitizen && sleep_available &&
			work_load >= definition.rest_threshold)
		snapshot.base_scores[static_cast<int>(Activity::Sleep)] =
				static_cast<std::int16_t>(
						definition.rest_base_score +
						activity_priority_bias(definition, Activity::Sleep));
	else
		snapshot.eligible &= ~(1u << static_cast<int>(Activity::Sleep));
	if (tree == TreeKind::EarthCitizen && social_available &&
			(snapshot.eligible & (1u << work))) {
		snapshot.eligible &= ~(1u << static_cast<int>(Activity::Rest));
		snapshot.eligible |= 1u << static_cast<int>(Activity::Social);
		snapshot.base_scores[static_cast<int>(Activity::Social)] =
				static_cast<std::int16_t>(
						definition.work_base_score +
						activity_priority_bias(definition, Activity::Social));
	}
	if (tree == TreeKind::EarthCitizen && eat_available) {
		snapshot.eligible |= 1u << static_cast<int>(Activity::Eat);
		snapshot.base_scores[static_cast<int>(Activity::Eat)] = static_cast<std::int16_t>(
				definition.work_base_score +
				activity_priority_bias(definition, Activity::Eat));
	}
	snapshot.base_scores[work] =
			static_cast<std::int16_t>(definition.work_base_score +
									  activity_priority_bias(definition, Activity::Work));
	snapshot.base_scores[rest] =
			static_cast<std::int16_t>(definition.rest_base_score +
									  activity_priority_bias(definition, Activity::Rest));
	snapshot.inputs[static_cast<std::size_t>(Feature::Health)] = q(health_fraction);
	snapshot.inputs[static_cast<std::size_t>(Feature::Food)] = q(satiety_fraction);
	snapshot.inputs[static_cast<std::size_t>(Feature::Fatigue)] = q(work_load);
	snapshot.inputs[static_cast<std::size_t>(Feature::Threat)] =
			threat_present ? static_cast<std::int16_t>(SCALE) : 0;
	snapshot.inputs[static_cast<std::size_t>(Feature::Cargo)] =
			cargo_present ? static_cast<std::int16_t>(SCALE) : 0;
	snapshot.inputs[static_cast<std::size_t>(Feature::Transfer)] =
			transfer_present ? static_cast<std::int16_t>(SCALE) : 0;
	snapshot.inputs[static_cast<std::size_t>(Feature::HomeDistance)] = q(home_distance);
	snapshot.inputs[static_cast<std::size_t>(Feature::JobAvailable)] =
			jobs > 0.0 ? static_cast<std::int16_t>(SCALE) : 0;
	snapshot.inputs[static_cast<std::size_t>(Feature::QueuePressure)] =
			q(static_cast<float>(std::min(jobs, 512.0) / 512.0));
	snapshot.inputs[static_cast<std::size_t>(Feature::TravelFailure)] =
			travel_failure ? static_cast<std::int16_t>(SCALE) : 0;
	snapshot.inputs[static_cast<std::size_t>(Feature::ActivityElapsed)] =
			q(activity_elapsed / 300.0f);
	const bool current_eligible =
			current_activity >= 0 &&
			current_activity < static_cast<int>(fm_mob_brain::OUTPUTS) &&
			(snapshot.eligible & (1u << current_activity));
	snapshot.inputs[static_cast<std::size_t>(Feature::CurrentActivityEligible)] =
			current_eligible ? static_cast<std::int16_t>(SCALE) : 0;
	return snapshot;
}

// Mandatory work is never sent through the model. Optional choices are
// bounded by the caller's eligibility mask and use the established neural
// score and switching-margin implementation. Shadow computes a proposal but
// commits the rule choice; failed inference also preserves the rule choice.
inline Decision decide(Mandatory mandatory, Mode mode, const Model *model,
		const fm_mob_brain::Snapshot &snapshot, int current, int rule_choice,
		std::int16_t switch_margin)
{
	Decision decision;
	decision.mandatory = mandatory;
	if (mandatory != Mandatory::None)
		return decision;
	if (rule_choice >= 0 && rule_choice < static_cast<int>(fm_mob_brain::OUTPUTS) &&
			(snapshot.eligible & (1u << rule_choice)))
		decision.selected = rule_choice;
	if (mode == Mode::Rules || !model)
		return decision;
	decision.neural_valid = fm_mob_brain::select(model->network.parameters, snapshot,
			current, switch_margin, decision.proposed);
	if (mode == Mode::Active && decision.neural_valid)
		decision.selected = decision.proposed;
	return decision;
}

struct ActivityTick
{
	int selected = -1;
	int proposed = -1;
	int current = -1;
	std::int16_t switch_margin = ACTIVITY_SWITCH_MARGIN;
	bool report_proposal = false;
	bool neural_committed = false;
	bool continue_job_selection = true;
	bool social_selected = false;
	bool defer_optional_activity = false;
	fm_mob_brain::Snapshot snapshot{};
	int rule_choice = -1;
};

inline ActivityTick tick_activity_brain(const TreeDefinition &tree, Mode mode,
		const Model *model, double jobs, Mandatory mandatory, float health_fraction,
		float satiety_fraction, std::string_view identity, ActivityTimingBook &timing,
		std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now(),
		bool threat_present = false, bool travel_failure = false,
		float home_distance = 0.0f, bool cargo_present = false,
		bool transfer_present = false, bool sleep_available = true,
		bool social_available = false, bool eat_available = false,
		bool force_evaluate = false)
{
	using fm_mob_brain::OUTPUTS;
	constexpr int work = static_cast<int>(Activity::Work);
	ActivityTick result;
	const auto tick_leaf = [&](Activity activity, std::uint32_t eligible,
								   bool is_mandatory = false) {
		return tick_activity_tree(
				tree, activity, eligible, is_mandatory, [&](Activity leaf) {
					result.selected = static_cast<int>(leaf);
					result.continue_job_selection =
							leaf != Activity::Rest && leaf != Activity::Eat;
					result.social_selected = leaf == Activity::Social;
					result.defer_optional_activity = leaf == Activity::Rest ||
													 leaf == Activity::Sleep ||
													 leaf == Activity::Eat;
					return true;
				});
	};
	if (mandatory != Mandatory::None) {
		Activity mandatory_activity = Activity::Work;
		bool has_mandatory_leaf = true;
		switch (mandatory) {
		case Mandatory::Transfer:
		case Mandatory::CargoDelivery:
		case Mandatory::QuarryReturn:
			mandatory_activity = Activity::Deliver;
			break;
		case Mandatory::CarriedItem:
			mandatory_activity = Activity::Work;
			break;
		case Mandatory::Sleep:
			mandatory_activity = Activity::Sleep;
			break;
		case Mandatory::Wake:
			mandatory_activity = Activity::Work;
			break;
		case Mandatory::None:
		case Mandatory::Defense:
		case Mandatory::Recovery:
		case Mandatory::LeasedJob:
			mandatory_activity = Activity::Work;
			break;
		default:
			has_mandatory_leaf = false;
			break;
		}
		if (has_mandatory_leaf) {
			const bool dispatched =
					tick_leaf(mandatory_activity, tree.mandatory_activities, true);
			if (dispatched) {
				result.rule_choice = static_cast<int>(mandatory_activity);
				if (!identity.empty()) {
					const std::string actor(identity);
					timing.observeMandatory(actor, now, mandatory_activity);
					result.snapshot = make_snapshot(tree, jobs, health_fraction,
							satiety_fraction, timing.workLoad(actor),
							timing.activityElapsed(actor, now), timing.current(actor),
							threat_present, travel_failure, home_distance, cargo_present,
							transfer_present, sleep_available, social_available);
				} else {
					result.snapshot = make_snapshot(tree, jobs, health_fraction,
							satiety_fraction, 0.0f, 0.0f, -1, threat_present,
							travel_failure, home_distance, cargo_present,
							transfer_present, sleep_available, social_available);
				}
				result.snapshot.eligible = tree.mandatory_activities;
			}
		}
		return result;
	}
	if (!std::isfinite(jobs) || jobs < 0.0 || jobs > 512.0 || std::floor(jobs) != jobs) {
		tick_leaf(Activity::Work, tree.eligible_activities);
		return result;
	}
	const bool has_identity = !identity.empty();
	const std::string actor(identity);
	if (has_identity) {
		const auto gate = timing.begin(actor, now);
		if (gate == ActivityTimingBook::Gate::Rest) {
			tick_leaf(Activity::Rest, tree.eligible_activities);
			return result;
		}
		if (gate == ActivityTimingBook::Gate::Sleep) {
			tick_leaf(Activity::Sleep, tree.eligible_activities);
			return result;
		}
		if (gate == ActivityTimingBook::Gate::Work && !force_evaluate) {
			tick_leaf(Activity::Work, tree.eligible_activities);
			return result;
		}
	}
	const int current = has_identity ? timing.current(actor) : -1;
	result.current = current;
	const float activity_elapsed =
			has_identity ? timing.activityElapsed(actor, now) : 0.0f;
	const float work_load = has_identity ? timing.workLoad(actor) : 0.0f;
	const auto snapshot = make_snapshot(tree, jobs, health_fraction, satiety_fraction,
			work_load, activity_elapsed, current, threat_present, travel_failure,
			home_distance, cargo_present, transfer_present, sleep_available,
			social_available, eat_available);
	const int rule_choice =
			work_load >= tree.rest_threshold ? static_cast<int>(Activity::Rest) : work;
	result.snapshot = snapshot;
	result.rule_choice = rule_choice;
	const Decision decision = decide(Mandatory::None, mode, model, snapshot, current,
			rule_choice, ACTIVITY_SWITCH_MARGIN);
	result.neural_committed = mode == Mode::Active && decision.neural_valid;
	if (decision.selected >= 0 && decision.selected < static_cast<int>(OUTPUTS)) {
		tick_leaf(static_cast<Activity>(decision.selected), snapshot.eligible);
	}
	if (has_identity) {
		if (result.selected == static_cast<int>(Activity::Rest) ||
				result.selected == static_cast<int>(Activity::Sleep) ||
				(jobs > 0.0 && result.selected >= 0 &&
						result.selected <= static_cast<int>(Activity::Social)))
			timing.finish(actor, now, static_cast<Activity>(result.selected),
					std::chrono::seconds(tree.rest_hold_seconds));
		else
			timing.defer(actor, now);
		result.report_proposal = timing.shouldReport(actor, now, decision.neural_valid);
	} else {
		result.report_proposal = decision.neural_valid;
	}
	if (result.report_proposal)
		result.proposed = decision.proposed;
	return result;
}
} // namespace fm_village_brain
