// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "fm_value.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class ModStorageDatabase;

namespace fm_village
{

bool validId(const char *text, std::size_t length);

// Find a job field inside a native village record without materializing Lua
// tables. Works with array-like or object-like job containers.
bool findJobField(const fm_value::Value &record, std::int64_t job_id,
		std::string_view field, fm_value::Value &out);

bool jobFields(const fm_value::Value &record, std::int64_t job_id,
		const std::vector<std::string> &fields, fm_value::Value &out);

bool job(const fm_value::Value &record, std::int64_t job_id, fm_value::Value &out);

bool appendJob(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t &assigned_id, std::int64_t &next_job);

bool appendJobUnique(fm_value::Value &record, const fm_value::Value &job,
		std::string_view unique_field, const fm_value::Value &unique_value,
		std::int64_t &assigned_id, std::int64_t &next_job);

bool updateGatherPriorities(fm_value::Value &record, std::string_view area_id,
		const fm_value::Value &priorities, bool &changed);
bool setStockTargets(fm_value::Value &record, const fm_value::Value &targets);

bool createRecord(fm_value::Value &out, std::string_view id,
		const fm_value::Value &meeting, const fm_value::Value &stockpile);
bool setResourceAreas(fm_value::Value &record, const fm_value::Value &areas);

bool removeJobsByField(fm_value::Value &record, std::string_view field,
		const fm_value::Value &value, std::string_view absent_field,
		fm_value::Value &removed_ids, bool &blocked);

bool appendJobDependent(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t parent_id, std::string_view resident_id,
		std::int64_t &assigned_id, std::int64_t &next_job);

bool appendJobToSource(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t source_id, std::string_view resident_id,
		std::string_view actor, std::int64_t &assigned_id,
		std::int64_t &next_job);

bool villageFields(const fm_value::Value &record,
		const std::vector<std::string> &fields, fm_value::Value &out);

bool jobId(const fm_value::Value &record, std::string_view kind,
		std::string_view field1, const fm_value::Value &value1,
		std::string_view field2, const fm_value::Value &value2,
		std::int64_t &out);

bool dependencyLinkAllowed(const fm_value::Value &record,
		std::int64_t parent_id, std::int64_t child_id);
bool unlinkJobPrerequisite(fm_value::Value &record, std::int64_t parent_id,
		std::int64_t child_id, bool &changed);
bool retireJobPrerequisite(fm_value::Value &record, std::int64_t job_id,
		std::string_view kind, bool &removed);
bool addJobPrerequisite(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t parent_id, std::string_view parent_resident,
		bool has_parent_resident, std::int64_t &assigned_id, bool &changed,
		std::string &error);
bool enqueueJob(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t &assigned_id, std::string &error);
bool jobCount(const fm_value::Value &record, std::int64_t &count);
bool addResident(fm_value::Value &record, std::string_view resident_id,
		const fm_value::Value &bed, bool homeless, std::string_view role,
		bool has_now, double now, std::string &error);
bool ensureStockTargetMin(fm_value::Value &record, std::string_view item,
		double needed, bool &changed);
bool jobFieldsList(const fm_value::Value &record,
		const std::vector<std::string> &fields, fm_value::Value &out);
bool clearVillageFields(fm_value::Value &record,
		const std::vector<std::string> &fields, bool &changed);
bool setProjectFields(fm_value::Value &record,
		const fm_value::Value &project_id, const fm_value::Value &fields,
		bool &changed);
bool clearProjectFields(fm_value::Value &record,
		const fm_value::Value &project_id,
		const std::vector<std::string> &fields, bool &changed);
bool markExhaustedAutoQuarry(fm_value::Value &record,
		std::string_view area_id, bool &added);
bool reconcileRegisteredCropPlant(fm_value::Value &record,
		std::int64_t job_id, std::string_view action);
bool markPerimeterSalvage(fm_value::Value &record,
		const fm_value::Value &receipt, bool &changed);
bool clearReturnedPlanting(fm_value::Value &record,
		std::string_view resident_id, std::string_view carried,
		std::int64_t delivery_job_id, bool has_delivery, bool &changed);
bool refreshNeedPriorities(fm_value::Value &record,
		const fm_value::Value &urgency, const fm_value::Value &leased,
		const fm_value::Value &food_tools, const fm_value::Value &meal_values,
		bool &changed);

bool clearResidentFields(fm_value::Value &record, std::string_view resident_id,
		const std::vector<std::string> &fields);

bool hasJobField(const fm_value::Value &record, std::string_view kind,
		std::string_view field, const fm_value::Value &value);
bool resident(const fm_value::Value &record, std::string_view resident_id,
		fm_value::Value &out);

bool stockPendingSlots(const fm_value::Value &record,
		std::string_view except_resident,
		std::optional<std::int64_t> except_job, fm_value::Value &locked,
		fm_value::Value &sapling_counts, fm_value::Value &hard_locked);

bool clearJobFields(fm_value::Value &record, std::int64_t job_id,
		const std::vector<std::string> &fields);
bool removeJob(fm_value::Value &record, std::int64_t job_id);

bool recordJobCounter(fm_value::Value &record, std::int64_t job_id,
		std::string_view field, std::int64_t maximum, std::int64_t &previous,
		std::int64_t &current);

bool recordPickupFailure(fm_value::Value &record, std::int64_t job_id,
		std::string_view source_guid, std::int64_t &previous, std::int64_t &current);

bool matchesHarvestDrop(
		const fm_value::Value &record, std::int64_t job_id, std::string_view source_guid);

bool residentCarry(const fm_value::Value &record, std::string_view resident_id,
		fm_value::Value &out);

class Store
{
public:
	Store(ModStorageDatabase *database, std::string mod_name);

	bool exists(const std::string &id) const;
	bool load(const std::string &id, fm_value::Value &out,
			std::string *error = nullptr) const;
	bool save(const fm_value::Value &record, std::string *error = nullptr) const;
	bool jobField(const std::string &id, std::int64_t job_id, std::string_view field,
			fm_value::Value &out, std::string *error = nullptr) const;
	bool jobFields(const std::string &id, std::int64_t job_id,
			const std::vector<std::string> &fields, fm_value::Value &out,
			std::string *error = nullptr) const;
	bool job(const std::string &id, std::int64_t job_id, fm_value::Value &out,
			std::string *error = nullptr) const;
	bool recordRouteFailure(const std::string &id, std::int64_t job_id,
			std::int64_t &previous, std::int64_t &current,
			std::string *error = nullptr) const;
	bool recordPickupFailure(const std::string &id, std::int64_t job_id,
			std::string_view source_guid, std::int64_t &previous, std::int64_t &current,
			std::string *error = nullptr) const;
	bool harvestDropOwned(const std::string &id, std::int64_t job_id,
			std::string_view source_guid, std::string *error = nullptr) const;
	bool residentCarry(const std::string &id, std::string_view resident_id,
			fm_value::Value &out, std::string *error = nullptr) const;
	bool field(const std::string &id, std::string_view field, fm_value::Value &out,
			std::string *error = nullptr) const;
	bool setJobFields(const std::string &id, std::int64_t job_id,
			const fm_value::Value &fields, std::string *error = nullptr) const;
	bool setResidentFields(const std::string &id, std::string_view resident_id,
			const fm_value::Value &fields, std::string *error = nullptr) const;
	bool clearJobFields(const std::string &id, std::int64_t job_id,
			const std::vector<std::string> &fields, std::string *error = nullptr) const;
	bool removeJob(const std::string &id, std::int64_t job_id,
			std::string *error = nullptr) const;
	bool appendJob(const std::string &id, const fm_value::Value &job,
			std::int64_t &assigned_id, std::string *error = nullptr) const;
	bool appendJobUnique(const std::string &id, const fm_value::Value &job,
			std::string_view unique_field, const fm_value::Value &unique_value,
			std::int64_t &assigned_id, std::string *error = nullptr) const;
	bool updateGatherPriorities(const std::string &id, std::string_view area_id,
			const fm_value::Value &priorities, std::string *error = nullptr) const;
	bool setStockTargets(const std::string &id, const fm_value::Value &targets,
			std::string *error = nullptr) const;
	bool create(const std::string &id, const fm_value::Value &meeting,
			const fm_value::Value &stockpile, std::string *error = nullptr) const;
	bool setVillageFields(const std::string &id, const fm_value::Value &fields,
			std::string *error = nullptr) const;
	bool setResourceAreas(const std::string &id, const fm_value::Value &areas,
			std::string *error = nullptr) const;
	bool removeJobsByField(const std::string &id, std::string_view field,
			const fm_value::Value &value, std::string_view absent_field,
			fm_value::Value &removed_ids, std::string *error = nullptr) const;
	bool hasJobField(const std::string &id, std::string_view kind,
			std::string_view field, const fm_value::Value &value,
			std::string *error = nullptr) const;
	bool resident(const std::string &id, std::string_view resident_id,
			fm_value::Value &out, std::string *error = nullptr) const;
	bool appendJobDependent(const std::string &id, const fm_value::Value &job,
			std::int64_t parent_id, std::string_view resident_id,
			std::int64_t &assigned_id, std::string *error = nullptr) const;
	bool clearResidentFields(const std::string &id, std::string_view resident_id,
			const std::vector<std::string> &fields,
			std::string *error = nullptr) const;
	bool appendJobToSource(const std::string &id, const fm_value::Value &job,
			std::int64_t source_id, std::string_view resident_id,
			std::string_view actor, std::int64_t &assigned_id,
			std::string *error = nullptr) const;
	bool fields(const std::string &id, const std::vector<std::string> &fields,
			fm_value::Value &out, std::string *error = nullptr) const;
	bool jobId(const std::string &id, std::string_view kind,
			std::string_view field1, const fm_value::Value &value1,
			std::string_view field2, const fm_value::Value &value2,
			std::int64_t &out, std::string *error = nullptr) const;
	bool linkJobPrerequisite(const std::string &id, std::int64_t parent_id,
			std::int64_t child_id, std::string *error = nullptr) const;
	bool unlinkJobPrerequisite(const std::string &id, std::int64_t parent_id,
			std::int64_t child_id, std::string *error = nullptr) const;
	bool retireJobPrerequisite(const std::string &id, std::int64_t job_id,
			std::string_view kind, std::string *error = nullptr) const;
	bool addJobPrerequisite(const std::string &id, const fm_value::Value &job,
			std::int64_t parent_id, std::string_view parent_resident,
			bool has_parent_resident, std::int64_t &assigned_id,
			std::string *error = nullptr) const;
	bool enqueue(const std::string &id, const fm_value::Value &job,
			std::int64_t &assigned_id, std::string *error = nullptr) const;
	bool jobCount(const std::string &id, std::int64_t &count,
			std::string *error = nullptr) const;
	bool addResident(const std::string &id, std::string_view resident_id,
			const fm_value::Value &bed, bool homeless, std::string_view role,
			bool has_now, double now, std::string *error = nullptr) const;
	bool ensureStockTargetMin(const std::string &id, std::string_view item,
			double needed, std::string *error = nullptr) const;
	bool jobs(const std::string &id, const std::vector<std::string> &fields,
			fm_value::Value &out, std::string *error = nullptr) const;
	bool clearVillageFields(const std::string &id,
			const std::vector<std::string> &fields,
			std::string *error = nullptr) const;
	bool setProjectFields(const std::string &id,
			const fm_value::Value &project_id, const fm_value::Value &fields,
			std::string *error = nullptr) const;
	bool clearProjectFields(const std::string &id,
			const fm_value::Value &project_id,
			const std::vector<std::string> &fields,
			std::string *error = nullptr) const;
	bool markExhaustedAutoQuarry(const std::string &id,
			std::string_view area_id, bool &added,
			std::string *error = nullptr) const;
	bool reconcileRegisteredCropPlant(const std::string &id,
			std::int64_t job_id, std::string_view action,
			std::string *error = nullptr) const;
	bool markPerimeterSalvage(const std::string &id,
			const fm_value::Value &receipt, std::string *error = nullptr) const;
	bool clearReturnedPlanting(const std::string &id,
			std::string_view resident_id, std::string_view carried,
			std::int64_t delivery_job_id, bool has_delivery,
			std::string *error = nullptr) const;
	bool refreshNeedPriorities(const std::string &id,
			const fm_value::Value &urgency, const fm_value::Value &leased,
			const fm_value::Value &food_tools, const fm_value::Value &meal_values,
			std::string *error = nullptr) const;
	bool stockPendingSlots(const std::string &id,
			std::string_view except_resident,
			std::optional<std::int64_t> except_job, fm_value::Value &locked,
			fm_value::Value &sapling_counts, fm_value::Value &hard_locked,
			std::string *error = nullptr) const;

private:
	ModStorageDatabase *m_database = nullptr;
	std::string m_mod_name;
};

} // namespace fm_village
