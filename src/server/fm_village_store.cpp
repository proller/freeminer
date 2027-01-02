// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_village_store.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "content/mods.h"

namespace fm_village
{
namespace
{
const fm_value::Value &keyVersion()
{
	static const fm_value::Value key = fm_value::Value::text("version");
	return key;
}

const fm_value::Value &keyId()
{
	static const fm_value::Value key = fm_value::Value::text("id");
	return key;
}

const fm_value::Value &keyResidents()
{
	static const fm_value::Value key = fm_value::Value::text("residents");
	return key;
}

const fm_value::Value &keyJobs()
{
	static const fm_value::Value key = fm_value::Value::text("jobs");
	return key;
}

const fm_value::Value &keyNextJob()
{
	static const fm_value::Value key = fm_value::Value::text("next_job");
	return key;
}

bool isIntegral(const fm_value::Value &value)
{
	if (value.type() == fm_value::Value::Type::Int)
		return true;
	if (value.type() != fm_value::Value::Type::Double)
		return false;
	const double number = value.asDouble();
	return std::isfinite(number) && std::floor(number) == number &&
		   number >= static_cast<double>(std::numeric_limits<std::int64_t>::min()) &&
		   number <= static_cast<double>(std::numeric_limits<std::int64_t>::max());
}

bool validateRecord(const fm_value::Value &record, const std::string &id)
{
	if (!record.isObject())
		return false;
	fm_value::Value version, stored_id, residents, jobs, next_job;
	if (!record.getMember(keyVersion(), version) || !isIntegral(version) ||
			version.asInt() != 1 || !record.getMember(keyId(), stored_id) ||
			!stored_id.isString() || stored_id.asString() != id ||
			!record.getMember(keyResidents(), residents) || !residents.isObject() ||
			!record.getMember(keyJobs(), jobs) || !(jobs.isArray() || jobs.isObject()) ||
			!record.getMember(keyNextJob(), next_job) || !isIntegral(next_job))
		return false;
	return true;
}

bool inspectJob(const fm_value::Value &job, std::int64_t job_id, std::string_view field,
		fm_value::Value &out)
{
	if (!job.isObject())
		return false;
	fm_value::Value id;
	if (!job.getMember(fm_value::Value::text("id"), id))
		return false;
	bool matches = false;
	if (id.type() == fm_value::Value::Type::Int)
		matches = id.asInt() == job_id;
	else if (id.type() == fm_value::Value::Type::Double)
		matches = id.asDouble() == static_cast<double>(job_id);
	else
		return false;
	if (!matches)
		return false;
	return job.getMember(fm_value::Value::text(std::string(field)), out);
}

bool findJobFieldIn(const fm_value::Value &jobs, std::int64_t job_id,
		std::string_view field, fm_value::Value &out)
{
	if (jobs.isArray()) {
		for (const fm_value::Value &job : jobs.children()) {
			if (inspectJob(job, job_id, field, out))
				return true;
		}
		return false;
	}
	if (!jobs.isObject())
		return false;
	for (const fm_value::Value &entry : jobs.children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		if (inspectJob(entry.children()[1], job_id, field, out))
			return true;
	}
	return false;
}
} // namespace

bool validId(const char *text, std::size_t length)
{
	if (!text || length == 0 || length > 64)
		return false;
	for (std::size_t i = 0; i < length; ++i) {
		const unsigned char byte = static_cast<unsigned char>(text[i]);
		if (!((byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') ||
					(byte >= 'a' && byte <= 'z') || text[i] == '_' || text[i] == '-'))
			return false;
	}
	return true;
}

fm_value::Value *findJobPtr(fm_value::Value &record, std::int64_t job_id)
{
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return nullptr;
	if (jobs->isArray()) {
		for (fm_value::Value &candidate : jobs->children()) {
			fm_value::Value id;
			if (!candidate.getMember(keyId(), id))
				continue;
			const bool match =
					(id.type() == fm_value::Value::Type::Int && id.asInt() == job_id) ||
					(id.type() == fm_value::Value::Type::Double &&
							id.asDouble() == static_cast<double>(job_id));
			if (match)
				return &candidate;
		}
		return nullptr;
	}
	if (!jobs->isObject())
		return nullptr;
	for (fm_value::Value &entry : jobs->children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		fm_value::Value &candidate = entry.children()[1];
		fm_value::Value id;
		if (!candidate.getMember(keyId(), id))
			continue;
		const bool match =
				(id.type() == fm_value::Value::Type::Int && id.asInt() == job_id) ||
				(id.type() == fm_value::Value::Type::Double &&
						id.asDouble() == static_cast<double>(job_id));
		if (match)
			return &candidate;
	}
	return nullptr;
}

bool recordJobCounter(fm_value::Value &record, std::int64_t job_id,
		std::string_view field, std::int64_t maximum, std::int64_t &previous,
		std::int64_t &current)
{
	if (maximum < 0)
		return false;
	fm_value::Value *job = findJobPtr(record, job_id);
	if (!job)
		return false;
	fm_value::Value *stored =
			job->getMemberPtr(fm_value::Value::text(std::string(field)));
	previous = 0;
	if (stored && isIntegral(*stored))
		previous = stored->asInt();
	previous = std::max<std::int64_t>(0, std::min<std::int64_t>(maximum, previous));
	current = std::min<std::int64_t>(maximum, previous + 1);
	if (!job->setMember(fm_value::Value::text(std::string(field)),
				fm_value::Value::integer(current)))
		return false;
	return true;
}

bool recordPickupFailure(fm_value::Value &record, std::int64_t job_id,
		std::string_view source_guid, std::int64_t &previous, std::int64_t &current)
{
	fm_value::Value *job = findJobPtr(record, job_id);
	if (!job)
		return false;
	fm_value::Value kind, phase, guid;
	if (!job->getMember(fm_value::Value::text("kind"), kind) ||
			kind.type() != fm_value::Value::Type::String || kind.asString() != "gather" ||
			!job->getMember(fm_value::Value::text("harvest_phase"), phase) ||
			phase.type() != fm_value::Value::Type::String ||
			phase.asString() != "harvested" ||
			!job->getMember(fm_value::Value::text("source_guid"), guid) ||
			guid.type() != fm_value::Value::Type::String ||
			guid.asString() != std::string(source_guid))
		return false;
	fm_value::Value *stored = job->getMemberPtr(fm_value::Value::text("pickup_failures"));
	previous = 0;
	if (stored && isIntegral(*stored))
		previous = stored->asInt();
	previous = std::max<std::int64_t>(0, std::min<std::int64_t>(3, previous));
	current = std::min<std::int64_t>(3, previous + 1);
	if (!job->setMember(fm_value::Value::text("pickup_failures"),
				fm_value::Value::integer(current)))
		return false;
	return true;
}

bool clearJobFields(fm_value::Value &record, std::int64_t job_id,
		const std::vector<std::string> &fields)
{
	fm_value::Value *job = findJobPtr(record, job_id);
	if (!job)
		return false;
	for (const std::string &field : fields)
		job->removeMember(fm_value::Value::text(field));
	return true;
}

static bool normalizeJobList(fm_value::Value &jobs)
{
	if (jobs.isArray())
		return true;
	if (!jobs.isObject())
		return false;
	std::vector<std::pair<std::int64_t, fm_value::Value>> entries;
	for (const auto &entry : jobs.children()) {
		if (!entry.isArray() || entry.children().size() != 2 ||
				!isIntegral(entry.children()[0]) || entry.children()[0].asInt() < 1)
			return false;
		entries.emplace_back(entry.children()[0].asInt(), entry.children()[1]);
	}
	std::sort(entries.begin(), entries.end(),
			[](const auto &a, const auto &b) { return a.first < b.first; });
	std::vector<fm_value::Value> list;
	list.reserve(entries.size());
	for (std::size_t i = 0; i < entries.size(); ++i) {
		if (i && entries[i - 1].first == entries[i].first)
			return false;
		list.push_back(std::move(entries[i].second));
	}
	jobs = fm_value::Value::array(std::move(list));
	return true;
}

bool removeJob(fm_value::Value &record, std::int64_t job_id)
{
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs || !normalizeJobList(*jobs))
		return false;
	for (std::size_t i = 0; i < jobs->children().size(); ++i) {
		fm_value::Value &candidate = jobs->children()[i];
		fm_value::Value id;
		if (!candidate.getMember(keyId(), id))
			continue;
		const bool match =
				(id.type() == fm_value::Value::Type::Int && id.asInt() == job_id) ||
				(id.type() == fm_value::Value::Type::Double &&
						id.asDouble() == static_cast<double>(job_id));
		if (match) {
			jobs->children().erase(
					jobs->children().begin() + static_cast<std::ptrdiff_t>(i));
			return true;
		}
	}
	return false;
}

const fm_value::Value *findJobPtr(const fm_value::Value &record, std::int64_t job_id)
{
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return nullptr;
	if (jobs->isArray()) {
		for (const fm_value::Value &candidate : jobs->children()) {
			fm_value::Value id;
			if (!candidate.getMember(keyId(), id))
				continue;
			const bool match =
					(id.type() == fm_value::Value::Type::Int && id.asInt() == job_id) ||
					(id.type() == fm_value::Value::Type::Double &&
							id.asDouble() == static_cast<double>(job_id));
			if (match)
				return &candidate;
		}
		return nullptr;
	}
	if (!jobs->isObject())
		return nullptr;
	for (const fm_value::Value &entry : jobs->children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		const fm_value::Value &candidate = entry.children()[1];
		fm_value::Value id;
		if (!candidate.getMember(keyId(), id))
			continue;
		const bool match =
				(id.type() == fm_value::Value::Type::Int && id.asInt() == job_id) ||
				(id.type() == fm_value::Value::Type::Double &&
						id.asDouble() == static_cast<double>(job_id));
		if (match)
			return &candidate;
	}
	return nullptr;
}

bool job(const fm_value::Value &record, std::int64_t job_id,
		fm_value::Value &out)
{
	const fm_value::Value *found = findJobPtr(record, job_id);
	if (!found)
		return false;
	out = *found;
	return true;
}

bool jobFields(const fm_value::Value &record, std::int64_t job_id,
		const std::vector<std::string> &fields, fm_value::Value &out)
{
	const fm_value::Value *job = findJobPtr(record, job_id);
	if (!job)
		return false;
	std::vector<fm_value::Value> entries;
	for (const std::string &field : fields) {
		fm_value::Value value;
		if (!job->getMember(fm_value::Value::text(field), value))
			continue;
		entries.push_back(
				fm_value::Value::array({fm_value::Value::text(field), std::move(value)}));
	}
	out = fm_value::Value::object(std::move(entries));
	return true;
}

bool residentCarry(
		const fm_value::Value &record, std::string_view resident_id, fm_value::Value &out)
{
	const fm_value::Value *residents = record.getMemberPtr(keyResidents());
	if (!residents || !residents->isObject())
		return false;
	const fm_value::Value *resident = nullptr;
	for (const fm_value::Value &entry : residents->children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		const fm_value::Value &key = entry.children()[0];
		if (key.type() == fm_value::Value::Type::String &&
				key.asString() == std::string(resident_id)) {
			resident = &entry.children()[1];
			break;
		}
	}
	if (!resident || !resident->isObject())
		return false;
	std::vector<fm_value::Value> fields;
	const fm_value::Value *carried =
			resident->getMemberPtr(fm_value::Value::text("carried"));
	const fm_value::Value *transfer =
			resident->getMemberPtr(fm_value::Value::text("transfer"));
	fields.push_back(fm_value::Value::array({fm_value::Value::text("stack"),
			carried && carried->isString() ? *carried : fm_value::Value::text("")}));
	if (transfer)
		fields.push_back(
				fm_value::Value::array({fm_value::Value::text("transfer"), *transfer}));
	out = fm_value::Value::object(std::move(fields));
	return true;
}

bool matchesHarvestDrop(
		const fm_value::Value &record, std::int64_t job_id, std::string_view source_guid)
{
	fm_value::Value kind, phase, guid;
	return findJobField(record, job_id, "kind", kind) &&
		   kind.type() == fm_value::Value::Type::String && kind.asString() == "gather" &&
		   findJobField(record, job_id, "harvest_phase", phase) &&
		   phase.type() == fm_value::Value::Type::String &&
		   phase.asString() == "harvested" &&
		   findJobField(record, job_id, "source_guid", guid) &&
		   guid.type() == fm_value::Value::Type::String &&
		   guid.asString() == std::string(source_guid);
}

bool findJobField(const fm_value::Value &record, std::int64_t job_id,
		std::string_view field, fm_value::Value &out)
{
	fm_value::Value jobs;
	if (!record.getMember(keyJobs(), jobs))
		return false;
	return findJobFieldIn(jobs, job_id, field, out);
}

Store::Store(ModStorageDatabase *database, std::string mod_name) :
		m_database(database), m_mod_name(std::move(mod_name))
{
}

bool Store::exists(const std::string &id) const
{
	if (!m_database || !validId(id.data(), id.size()))
		return false;
	ModStorage storage(m_mod_name, m_database);
	std::string raw;
	return storage.getStringToRef("village:" + id, raw) && !raw.empty();
}

bool Store::load(const std::string &id, fm_value::Value &out, std::string *error) const
{
	if (!m_database || !validId(id.data(), id.size())) {
		if (error)
			*error = "invalid village id";
		return false;
	}
	ModStorage storage(m_mod_name, m_database);
	std::string raw;
	if (!storage.getStringToRef("village:" + id, raw) || raw.empty()) {
		if (error)
			*error = "unknown village";
		return false;
	}
	fm_value::Value record;
	if (!fm_value::decode(raw, record) || !validateRecord(record, id)) {
		if (error)
			*error = "invalid or unsupported village record";
		return false;
	}
	out = std::move(record);
	return true;
}

bool Store::save(const fm_value::Value &record, std::string *error) const
{
	if (!m_database) {
		if (error)
			*error = "village storage unavailable";
		return false;
	}
	fm_value::Value stored_id;
	if (!record.isObject() || !record.getMember(keyId(), stored_id) ||
			!stored_id.isString() ||
			!validId(stored_id.asString().data(), stored_id.asString().size())) {
		if (error)
			*error = "invalid village id";
		return false;
	}
	const std::string &id = stored_id.asString();
	if (!validateRecord(record, id)) {
		if (error)
			*error = "invalid or unsupported village record";
		return false;
	}
	std::string encoded;
	if (!fm_value::encode(record, encoded)) {
		if (error)
			*error = "village serialization failed";
		return false;
	}
	ModStorage storage(m_mod_name, m_database);
	const std::string key = "village:" + id;
	if (!storage.setString(key, encoded)) {
		if (error)
			*error = "village storage write failed";
		return false;
	}
	std::string readback;
	if (!storage.getStringToRef(key, readback) || readback != encoded) {
		if (error)
			*error = "village storage readback mismatch";
		return false;
	}
	return true;
}

bool Store::jobField(const std::string &id, std::int64_t job_id, std::string_view field,
		fm_value::Value &out, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!findJobField(record, job_id, field, out)) {
		if (error)
			*error = "job field unavailable";
		return false;
	}
	return true;
}

bool Store::recordRouteFailure(const std::string &id, std::int64_t job_id,
		std::int64_t &previous, std::int64_t &current, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!recordJobCounter(record, job_id, "route_failure_count", 8, previous, current)) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	return save(record, error);
}
bool Store::recordPickupFailure(const std::string &id, std::int64_t job_id,
		std::string_view source_guid, std::int64_t &previous, std::int64_t &current,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::recordPickupFailure(
				record, job_id, source_guid, previous, current)) {
		if (error)
			*error = "pickup job unavailable";
		return false;
	}
	return save(record, error);
}
bool Store::harvestDropOwned(const std::string &id, std::int64_t job_id,
		std::string_view source_guid, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!matchesHarvestDrop(record, job_id, source_guid)) {
		if (error)
			*error = "harvest drop unavailable";
		return false;
	}
	return true;
}
bool Store::residentCarry(const std::string &id, std::string_view resident_id,
		fm_value::Value &out, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::residentCarry(record, resident_id, out)) {
		if (error)
			*error = "resident unavailable";
		return false;
	}
	return true;
}
bool Store::field(const std::string &id, std::string_view field, fm_value::Value &out,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!record.getMember(fm_value::Value::text(std::string(field)), out)) {
		if (error)
			*error = "village field unavailable";
		return false;
	}
	return true;
}

bool Store::setJobFields(const std::string &id, std::int64_t job_id,
		const fm_value::Value &fields, std::string *error) const
{
	if (!fields.isObject()) {
		if (error)
			*error = "invalid job fields";
		return false;
	}
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	fm_value::Value *job = findJobPtr(record, job_id);
	if (!job) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	for (const fm_value::Value &entry : fields.children()) {
		if (!entry.isArray() || entry.children().size() != 2 ||
				!entry.children()[0].isKey() ||
				!job->setMember(entry.children()[0], entry.children()[1])) {
			if (error)
				*error = "invalid job field";
			return false;
		}
	}
	return save(record, error);
}
bool Store::jobFields(const std::string &id, std::int64_t job_id,
		const std::vector<std::string> &fields, fm_value::Value &out,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::jobFields(record, job_id, fields, out)) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	return true;
}
bool Store::setResidentFields(const std::string &id, std::string_view resident_id,
		const fm_value::Value &fields, std::string *error) const
{
	if (!fields.isObject()) {
		if (error)
			*error = "invalid resident fields";
		return false;
	}
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	fm_value::Value *residents = record.getMemberPtr(keyResidents());
	if (!residents || !residents->isObject()) {
		if (error)
			*error = "residents unavailable";
		return false;
	}
	fm_value::Value *resident = nullptr;
	for (fm_value::Value &entry : residents->children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		const fm_value::Value &key = entry.children()[0];
		if (key.type() == fm_value::Value::Type::String &&
				key.asString() == std::string(resident_id)) {
			resident = &entry.children()[1];
			break;
		}
	}
	if (!resident || !resident->isObject()) {
		if (error)
			*error = "resident unavailable";
		return false;
	}
	for (const fm_value::Value &entry : fields.children()) {
		if (!entry.isArray() || entry.children().size() != 2 ||
				!entry.children()[0].isKey() ||
				!resident->setMember(entry.children()[0], entry.children()[1])) {
			if (error)
				*error = "invalid resident field";
			return false;
		}
	}
	return save(record, error);
}
bool Store::clearJobFields(const std::string &id, std::int64_t job_id,
		const std::vector<std::string> &fields, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::clearJobFields(record, job_id, fields)) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	return save(record, error);
}

bool Store::removeJob(
		const std::string &id, std::int64_t job_id, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::removeJob(record, job_id)) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	return save(record, error);
}
namespace
{
bool integralKey(const fm_value::Value &value, std::int64_t &out)
{
	if (value.type() == fm_value::Value::Type::Int) {
		out = value.asInt();
		return true;
	}
	if (value.type() != fm_value::Value::Type::Double)
		return false;
	const double number = value.asDouble();
	if (!std::isfinite(number) || std::floor(number) != number)
		return false;
	out = static_cast<std::int64_t>(number);
	return true;
}

bool truthy(const fm_value::Value *value)
{
	if (!value || value->isNull())
		return false;
	if (value->type() == fm_value::Value::Type::Bool)
		return value->asBool();
	return true;
}

std::string stringField(const fm_value::Value &object, const char *name)
{
	const fm_value::Value *value =
			object.getMemberPtr(fm_value::Value::text(name));
	return value && value->isString() ? value->asString() : std::string();
}

template <typename F>
void forEachEntry(const fm_value::Value &container, F fn)
{
	if (container.isArray()) {
		for (std::size_t i = 0; i < container.children().size(); ++i)
			fn(fm_value::Value::integer(static_cast<std::int64_t>(i + 1)),
					container.children()[i]);
		return;
	}
	if (!container.isObject())
		return;
	for (const fm_value::Value &entry : container.children()) {
		if (entry.isArray() && entry.children().size() == 2)
			fn(entry.children()[0], entry.children()[1]);
	}
}

template <typename F>
void forEachValue(const fm_value::Value &container, F fn)
{
	if (container.isArray()) {
		for (const fm_value::Value &child : container.children())
			fn(child);
		return;
	}
	if (!container.isObject())
		return;
	for (const fm_value::Value &entry : container.children()) {
		if (entry.isArray() && entry.children().size() == 2)
			fn(entry.children()[1]);
	}
}

template <typename F>
void forEachValueMutable(fm_value::Value &container, F fn)
{
	if (container.isArray()) {
		for (fm_value::Value &child : container.children())
			fn(child);
		return;
	}
	if (!container.isObject())
		return;
	for (fm_value::Value &entry : container.children()) {
		if (entry.isArray() && entry.children().size() == 2)
			fn(entry.children()[1]);
	}
}

fm_value::Value boolMapObject(const std::map<std::int64_t, bool> &values)
{
	std::vector<fm_value::Value> entries;
	entries.reserve(values.size());
	for (const auto &entry : values) {
		entries.push_back(fm_value::Value::array(
				{fm_value::Value::integer(entry.first),
						fm_value::Value::boolean(entry.second)}));
	}
	return fm_value::Value::object(std::move(entries));
}

fm_value::Value countMapObject(const std::map<std::int64_t, std::int64_t> &values)
{
	std::vector<fm_value::Value> entries;
	entries.reserve(values.size());
	for (const auto &entry : values) {
		entries.push_back(fm_value::Value::array(
				{fm_value::Value::integer(entry.first),
						fm_value::Value::integer(entry.second)}));
	}
	return fm_value::Value::object(std::move(entries));
}
} // namespace

bool jobFieldValueExists(const fm_value::Value &record,
		std::string_view field, const fm_value::Value &value)
{
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	bool found = false;
	forEachValue(*jobs, [&](const fm_value::Value &job) {
		if (found || !job.isObject())
			return;
		fm_value::Value stored;
		if (job.getMember(fm_value::Value::text(std::string(field)), stored) &&
				stored.equals(value))
			found = true;
	});
	return found;
}

namespace
{
bool validItemName(const std::string &name)
{
	if (name.empty() || name.size() > 128)
		return false;
	bool colon = false;
	for (std::size_t i = 0; i < name.size(); ++i) {
		const unsigned char byte = static_cast<unsigned char>(name[i]);
		if (byte == ':') {
			if (colon || i == 0 || i + 1 == name.size())
				return false;
			colon = true;
			continue;
		}
		if (!((byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') ||
					(byte >= 'a' && byte <= 'z') || name[i] == '_' ||
					name[i] == '-'))
			return false;
	}
	return colon;
}

bool integralInRange(const fm_value::Value *value, std::int64_t minimum,
		std::int64_t maximum, std::int64_t &out)
{
	if (!value || !isIntegral(*value))
		return false;
	const std::int64_t number = value->asInt();
	if (number < minimum || number > maximum)
		return false;
	out = number;
	return true;
}
} // namespace

namespace
{
bool normalizePosition(const fm_value::Value &position, fm_value::Value &out)
{
	if (!position.isObject())
		return false;
	std::vector<fm_value::Value> axes;
	for (const char *axis : {"x", "y", "z"}) {
		const fm_value::Value *value =
				position.getMemberPtr(fm_value::Value::text(axis));
		std::int64_t number = 0;
		if (!value || !isIntegral(*value))
			return false;
		number = value->asInt();
		if (number < -300000 || number > 300000)
			return false;
		axes.push_back(fm_value::Value::array(
				{fm_value::Value::text(axis), fm_value::Value::integer(number)}));
	}
	out = fm_value::Value::object(std::move(axes));
	return true;
}
} // namespace

bool createRecord(fm_value::Value &out, std::string_view id,
		const fm_value::Value &meeting, const fm_value::Value &stockpile)
{
	if (!validId(id.data(), id.size()))
		return false;
	fm_value::Value center, chest;
	if (!normalizePosition(meeting, center) ||
			!normalizePosition(stockpile, chest))
		return false;
	out = fm_value::Value::object({
		fm_value::Value::array({fm_value::Value::text("version"),
				fm_value::Value::integer(1)}),
		fm_value::Value::array({fm_value::Value::text("id"),
				fm_value::Value::text(std::string(id))}),
		fm_value::Value::array({fm_value::Value::text("meeting"), center}),
		fm_value::Value::array({fm_value::Value::text("stockpile"), chest}),
		fm_value::Value::array({fm_value::Value::text("residents"),
				fm_value::Value::object({})}),
		fm_value::Value::array({fm_value::Value::text("jobs"),
				fm_value::Value::array({})}),
		fm_value::Value::array({fm_value::Value::text("next_job"),
				fm_value::Value::integer(1)}),
	});
	return true;
}

bool setStockTargets(fm_value::Value &record, const fm_value::Value &targets)
{
	if (!record.isObject() || !targets.isObject())
		return false;
	std::vector<fm_value::Value> entries;
	std::size_t count = 0;
	for (const fm_value::Value &entry : targets.children()) {
		if (!entry.isArray() || entry.children().size() != 2 ||
				!entry.children()[0].isString())
			return false;
		if (++count > 64)
			return false;
		const std::string name = entry.children()[0].asString();
		if (!validItemName(name) || !entry.children()[1].isObject())
			return false;
		const fm_value::Value &target = entry.children()[1];
		std::int64_t base = 0, per_resident = 0;
		const fm_value::Value *base_value =
				target.getMemberPtr(fm_value::Value::text("base"));
		const fm_value::Value *per_value =
				target.getMemberPtr(fm_value::Value::text("per_resident"));
		if (base_value &&
				!integralInRange(base_value, 0, 1000000, base))
			return false;
		if (per_value &&
				!integralInRange(per_value, 0, 10000, per_resident))
			return false;
		std::vector<fm_value::Value> normalized;
		normalized.push_back(fm_value::Value::array(
				{fm_value::Value::text("base"), fm_value::Value::integer(base)}));
		normalized.push_back(fm_value::Value::array(
				{fm_value::Value::text("per_resident"),
						fm_value::Value::integer(per_resident)}));
		entries.push_back(fm_value::Value::array(
				{fm_value::Value::text(name),
						fm_value::Value::object(std::move(normalized))}));
	}
	return record.setMember(fm_value::Value::text("stock_targets"),
			fm_value::Value::object(std::move(entries)));
}

namespace
{
bool normalizeArea(const fm_value::Value &area, fm_value::Value &out)
{
	if (!area.isObject())
		return false;
	const fm_value::Value *id = area.getMemberPtr(fm_value::Value::text("id"));
	const fm_value::Value *kind =
			area.getMemberPtr(fm_value::Value::text("kind"));
	const fm_value::Value *actor =
			area.getMemberPtr(fm_value::Value::text("actor"));
	const fm_value::Value *min = area.getMemberPtr(fm_value::Value::text("min"));
	const fm_value::Value *max = area.getMemberPtr(fm_value::Value::text("max"));
	if (!id || !id->isString() ||
			!validId(id->asString().data(), id->asString().size()) ||
			!kind || !kind->isString() ||
			!validId(kind->asString().data(), kind->asString().size()) ||
			!actor || !actor->isString() || actor->asString().size() > 64 ||
			!min || !max)
		return false;
	fm_value::Value min_value, max_value;
	if (!normalizePosition(*min, min_value) ||
			!normalizePosition(*max, max_value))
		return false;
	std::int64_t volume = 1;
	for (const char *axis : {"x", "y", "z"}) {
		const fm_value::Value *min_axis =
				min_value.getMemberPtr(fm_value::Value::text(axis));
		const fm_value::Value *max_axis =
				max_value.getMemberPtr(fm_value::Value::text(axis));
		std::int64_t minimum = 0, maximum = 0;
		if (!min_axis || !max_axis || !isIntegral(*min_axis) ||
				!isIntegral(*max_axis))
			return false;
		minimum = min_axis->asInt();
		maximum = max_axis->asInt();
		const std::int64_t size = maximum - minimum + 1;
		if (size < 1 || size > 32)
			return false;
		volume *= size;
		if (volume > 4096)
			return false;
	}
	out = fm_value::Value::object({
		fm_value::Value::array({fm_value::Value::text("id"), *id}),
		fm_value::Value::array({fm_value::Value::text("kind"), *kind}),
		fm_value::Value::array({fm_value::Value::text("actor"), *actor}),
		fm_value::Value::array({fm_value::Value::text("min"), min_value}),
		fm_value::Value::array({fm_value::Value::text("max"), max_value}),
	});
	return true;
}
} // namespace

bool removeJobsByField(fm_value::Value &record, std::string_view field,
		const fm_value::Value &value, std::string_view absent_field,
		fm_value::Value &removed_ids, bool &blocked)
{
	blocked = false;
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	auto matches = [&](const fm_value::Value &job) {
		if (!job.isObject())
			return false;
		fm_value::Value stored;
		return job.getMember(fm_value::Value::text(std::string(field)), stored) &&
				stored.equals(value);
	};
	auto blockedJob = [&](const fm_value::Value &job) {
		if (!matches(job) || absent_field.empty())
			return false;
		return truthy(job.getMemberPtr(
				fm_value::Value::text(std::string(absent_field))));
	};
	if (jobs->isArray()) {
		for (const fm_value::Value &job : jobs->children()) {
			if (blockedJob(job)) {
				blocked = true;
				return false;
			}
		}
	} else if (jobs->isObject()) {
		for (const fm_value::Value &entry : jobs->children()) {
			if (!entry.isArray() || entry.children().size() != 2)
				continue;
			if (blockedJob(entry.children()[1])) {
				blocked = true;
				return false;
			}
		}
	} else {
		return false;
	}
	std::vector<fm_value::Value> ids;
	if (jobs->isArray()) {
		for (std::size_t i = jobs->children().size(); i > 0; --i) {
			fm_value::Value &job = jobs->children()[i - 1];
			if (!matches(job))
				continue;
			fm_value::Value id;
			if (job.getMember(fm_value::Value::text("id"), id))
				ids.push_back(id);
			jobs->children().erase(
					jobs->children().begin() + static_cast<std::ptrdiff_t>(i - 1));
		}
	} else {
		for (std::size_t i = jobs->children().size(); i > 0; --i) {
			fm_value::Value &entry = jobs->children()[i - 1];
			if (!entry.isArray() || entry.children().size() != 2 ||
					!matches(entry.children()[1]))
				continue;
			fm_value::Value id;
			if (entry.children()[1].getMember(fm_value::Value::text("id"), id))
				ids.push_back(id);
			jobs->children().erase(
					jobs->children().begin() + static_cast<std::ptrdiff_t>(i - 1));
		}
	}
	removed_ids = fm_value::Value::array(std::move(ids));
	return true;
}

bool setResourceAreas(fm_value::Value &record, const fm_value::Value &areas)
{
	if (!record.isObject() || !areas.isArray() ||
			areas.children().size() > 32)
		return false;
	std::vector<fm_value::Value> result;
	std::set<std::string> ids;
	for (const fm_value::Value &area : areas.children()) {
		fm_value::Value normalized;
		if (!normalizeArea(area, normalized))
			return false;
		fm_value::Value id;
		if (!normalized.getMember(fm_value::Value::text("id"), id))
			return false;
		if (!ids.insert(id.asString()).second)
			return false;
		result.push_back(std::move(normalized));
	}
	const fm_value::Value *grade_plan =
			record.getMemberPtr(fm_value::Value::text("grade_plan"));
	const fm_value::Value *grade_area = grade_plan && grade_plan->isObject()
			? grade_plan->getMemberPtr(fm_value::Value::text("area"))
			: nullptr;
	if (grade_area && (!grade_area->isObject() || result.size() >= 32))
		return false;
	if (grade_area) {
		fm_value::Value grade_id;
		if (!grade_area->getMember(fm_value::Value::text("id"), grade_id) ||
				!grade_id.isString() || ids.count(grade_id.asString()) == 0) {
			fm_value::Value normalized;
			if (!normalizeArea(*grade_area, normalized))
				return false;
			if (stringField(normalized, "kind") != "grade" ||
					stringField(*grade_plan, "actor") !=
							stringField(normalized, "actor"))
				return false;
			result.push_back(std::move(normalized));
		}
	}
	return record.setMember(fm_value::Value::text("resource_areas"),
			fm_value::Value::array(std::move(result)));
}

namespace
{
bool containsId(const fm_value::Value &container, std::int64_t id)
{
	if (container.isArray()) {
		for (const fm_value::Value &child : container.children()) {
			std::int64_t value = 0;
			if (integralKey(child, value) && value == id)
				return true;
		}
		return false;
	}
	if (!container.isObject())
		return false;
	for (const fm_value::Value &entry : container.children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		std::int64_t value = 0;
		if (integralKey(entry.children()[0], value) && value == id)
			return true;
	}
	return false;
}

bool mapPriority(const fm_value::Value &map, const std::string &name,
		std::int64_t &out)
{
	const fm_value::Value *value =
			map.getMemberPtr(fm_value::Value::text(name));
	return value && integralKey(*value, out);
}

bool isFoodName(const std::string &name, const fm_value::Value &meal_values)
{
	if (name.empty())
		return false;
	if (name == "farming:wheat" || name == "farming:flour")
		return true;
	return meal_values.getMemberPtr(fm_value::Value::text(name)) != nullptr;
}

bool emptyStringField(const fm_value::Value &object, const char *name)
{
	const fm_value::Value *value =
			object.getMemberPtr(fm_value::Value::text(name));
	return !value || value->isNull() ||
			(value->isString() && value->asString().empty());
}
} // namespace

bool hasJobField(const fm_value::Value &record, std::string_view kind,
		std::string_view field, const fm_value::Value &value)
{
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	bool found = false;
	forEachValue(*jobs, [&](const fm_value::Value &job) {
		if (found || !job.isObject() || stringField(job, "kind") != std::string(kind))
			return;
		fm_value::Value stored;
		if (job.getMember(fm_value::Value::text(std::string(field)), stored) &&
				stored.equals(value))
			found = true;
	});
	return found;
}

bool resident(const fm_value::Value &record, std::string_view resident_id,
		fm_value::Value &out)
{
	const fm_value::Value *residents = record.getMemberPtr(keyResidents());
	if (!residents || !residents->isObject())
		return false;
	for (const fm_value::Value &entry : residents->children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		const fm_value::Value &key = entry.children()[0];
		if (key.isString() && key.asString() == std::string(resident_id)) {
			out = entry.children()[1];
			return true;
		}
	}
	return false;
}

bool appendJobDependent(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t parent_id, std::string_view resident_id,
		std::int64_t &assigned_id, std::int64_t &next_job)
{
	fm_value::Value *parent = findJobPtr(record, parent_id);
	if (!parent || !parent->isObject() ||
			stringField(*parent, "kind") != "plant_wheat")
		return false;
	if (!emptyStringField(*parent, "resident") &&
			stringField(*parent, "resident") != std::string(resident_id))
		return false;
	fm_value::Value *depends =
			parent->getMemberPtr(fm_value::Value::text("depends_on"));
	if (depends && !(depends->isArray() || depends->isObject()))
		return false;
	if (depends && depends->children().size() >= 16)
		return false;
	if (!appendJob(record, job, assigned_id, next_job))
		return false;
	parent = findJobPtr(record, parent_id);
	if (!parent)
		return false;
	depends = parent->getMemberPtr(fm_value::Value::text("depends_on"));
	if (!depends) {
		parent->setMember(fm_value::Value::text("depends_on"),
				fm_value::Value::array({}));
		depends = parent->getMemberPtr(fm_value::Value::text("depends_on"));
	}
	if (!depends)
		return false;
	if (depends->isArray()) {
		depends->children().push_back(fm_value::Value::integer(assigned_id));
	} else {
		depends->children().push_back(fm_value::Value::array(
				{fm_value::Value::integer(
						 static_cast<std::int64_t>(depends->children().size()) + 1),
						fm_value::Value::integer(assigned_id)}));
	}
	parent->setMember(fm_value::Value::text("resident"),
			fm_value::Value::text(std::string(resident_id)));
	return true;
}

bool jobCount(const fm_value::Value &record, std::int64_t &count)
{
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs || !(jobs->isArray() || jobs->isObject()))
		return false;
	count = static_cast<std::int64_t>(jobs->children().size());
	return true;
}

bool jobFieldsList(const fm_value::Value &record,
		const std::vector<std::string> &fields, fm_value::Value &out)
{
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs || !(jobs->isArray() || jobs->isObject()))
		return false;
	out = fm_value::Value::array({});
	forEachValue(*jobs, [&](const fm_value::Value &job) {
		if (!job.isObject())
			return;
		fm_value::Value selected = fm_value::Value::object({});
		if (const fm_value::Value *id =
						job.getMemberPtr(fm_value::Value::text("id")))
			selected.setMember(fm_value::Value::text("id"), *id);
		for (const std::string &field : fields) {
			if (field == "id")
				continue;
			const fm_value::Value *value =
					job.getMemberPtr(fm_value::Value::text(field));
			if (value)
				selected.setMember(fm_value::Value::text(field), *value);
		}
		out.children().push_back(std::move(selected));
	});
	return true;
}

bool automaticQuarryId(std::string_view id)
{
	constexpr std::string_view prefix = "quarry_";
	if (id.size() <= prefix.size() ||
			id.substr(0, prefix.size()) != prefix)
		return false;
	std::size_t pos = prefix.size();
	for (int part = 0; part < 3; ++part) {
		if (pos < id.size() && id[pos] == '-')
			++pos;
		const std::size_t digits = pos;
		while (pos < id.size() && id[pos] >= '0' && id[pos] <= '9')
			++pos;
		if (pos == digits)
			return false;
		if (part < 2) {
			if (pos >= id.size() || id[pos] != '_')
				return false;
			++pos;
		}
	}
	return pos == id.size();
}

bool markExhaustedAutoQuarry(fm_value::Value &record,
		std::string_view area_id, bool &added)
{
	added = false;
	const fm_value::Value *areas =
			record.getMemberPtr(fm_value::Value::text("resource_areas"));
	if (!areas || !areas->isArray())
		return false;
	const fm_value::Value *area = nullptr;
	for (const fm_value::Value &candidate : areas->children()) {
		if (!candidate.isObject())
			continue;
		const fm_value::Value *id =
				candidate.getMemberPtr(fm_value::Value::text("id"));
		if (id && id->isString() &&
				id->asString() == std::string(area_id) &&
				stringField(candidate, "kind") == "stone" &&
				automaticQuarryId(area_id)) {
			area = &candidate;
			break;
		}
	}
	if (!area)
		return false;
	fm_value::Value min_value, max_value;
	bool has_min = false, has_max = false;
	if (const fm_value::Value *min =
					area->getMemberPtr(fm_value::Value::text("min"))) {
		min_value = *min;
		has_min = true;
	}
	if (const fm_value::Value *max =
					area->getMemberPtr(fm_value::Value::text("max"))) {
		max_value = *max;
		has_max = true;
	}
	fm_value::Value *exhausted = record.getMemberPtr(
			fm_value::Value::text("exhausted_auto_quarries"));
	if (!exhausted || exhausted->isNull()) {
		record.setMember(fm_value::Value::text("exhausted_auto_quarries"),
				fm_value::Value::object({}));
		exhausted = record.getMemberPtr(
				fm_value::Value::text("exhausted_auto_quarries"));
	}
	if (!exhausted || !exhausted->isObject())
		return false;
	if (exhausted->getMemberPtr(fm_value::Value::text(std::string(area_id))))
		return true;
	std::int64_t count = 0;
	forEachEntry(*exhausted, [&](const fm_value::Value &,
									 const fm_value::Value &) { ++count; });
	if (count >= 128)
		return false;
	fm_value::Value entry = fm_value::Value::object({});
	if (has_min)
		entry.setMember(fm_value::Value::text("min"), min_value);
	if (has_max)
		entry.setMember(fm_value::Value::text("max"), max_value);
	if (!exhausted->setMember(fm_value::Value::text(std::string(area_id)),
				std::move(entry)))
		return false;
	added = true;
	return true;
}

bool reconcileRegisteredCropPlant(fm_value::Value &record,
		std::int64_t job_id, std::string_view action)
{
	fm_value::Value *job = findJobPtr(record, job_id);
	if (!job || stringField(*job, "kind") != "plant_crop")
		return false;
	if (action == "retry")
		return clearJobFields(record, job_id, {"plant_phase", "seed_before"});
	if (action == "accept") {
		const fm_value::Value *resident_id =
				job->getMemberPtr(fm_value::Value::text("resident"));
		if (!resident_id || !resident_id->isString())
			return false;
		fm_value::Value *residents =
				record.getMemberPtr(keyResidents());
		if (!residents || !residents->isObject())
			return false;
		fm_value::Value *resident =
				residents->getMemberPtr(fm_value::Value::text(resident_id->asString()));
		if (!resident || !resident->isObject())
			return false;
		return job->setMember(fm_value::Value::text("plant_phase"),
					   fm_value::Value::text("committed")) &&
				resident->setMember(fm_value::Value::text("carried"),
						fm_value::Value::text(""));
	}
	if (action == "ack")
		return removeJob(record, job_id);
	return false;
}

const fm_value::Value *valueAt(const fm_value::Value &container,
		std::int64_t index)
{
	if (index < 1)
		return nullptr;
	if (container.isArray()) {
		const std::vector<fm_value::Value> &children = container.children();
		if (static_cast<std::size_t>(index) > children.size())
			return nullptr;
		return &children[static_cast<std::size_t>(index - 1)];
	}
	if (container.isObject())
		return container.getMemberPtr(fm_value::Value::integer(index));
	return nullptr;
}

bool truthyValue(const fm_value::Value *value)
{
	if (!value || value->isNull())
		return false;
	if (value->type() == fm_value::Value::Type::Bool)
		return value->asBool();
	return true;
}

bool markPerimeterSalvage(fm_value::Value &record,
		const fm_value::Value &receipt, bool &changed)
{
	changed = false;
	if (!receipt.isObject())
		return false;
	const fm_value::Value *loop_id =
			receipt.getMemberPtr(fm_value::Value::text("loop"));
	const fm_value::Value *index_value =
			receipt.getMemberPtr(fm_value::Value::text("index"));
	std::int64_t index = 0;
	if (!loop_id || !loop_id->isString() ||
			!index_value || !integralKey(*index_value, index) || index < 1)
		return false;
	fm_value::Value *loops =
			record.getMemberPtr(fm_value::Value::text("perimeter_loops"));
	if (!loops || !loops->isObject())
		return false;
	fm_value::Value *loop =
			loops->getMemberPtr(fm_value::Value::text(loop_id->asString()));
	if (!loop || !loop->isObject())
		return false;
	fm_value::Value *retirement =
			loop->getMemberPtr(fm_value::Value::text("retirement"));
	if (!retirement || !retirement->isObject())
		return false;
	const std::string phase = stringField(*retirement, "phase");
	if (phase != "removing" && phase != "rollback")
		return false;
	const fm_value::Value *next_index =
			retirement->getMemberPtr(fm_value::Value::text("next_index"));
	std::int64_t stored_next = 0;
	if (!next_index || !integralKey(*next_index, stored_next) ||
			stored_next != index)
		return false;
	fm_value::Value *removed =
			retirement->getMemberPtr(fm_value::Value::text("removed"));
	if (!removed || !truthyValue(valueAt(*removed, index)))
		return false;
	fm_value::Value *received =
			retirement->getMemberPtr(fm_value::Value::text("received"));
	if (!received || !(received->isArray() || received->isObject())) {
		retirement->setMember(fm_value::Value::text("received"),
				fm_value::Value::object({}));
		received = retirement->getMemberPtr(fm_value::Value::text("received"));
	}
	if (!received || !(received->isArray() || received->isObject()))
		return false;
	const fm_value::Value *current = valueAt(*received, index);
	if (truthyValue(current))
		return true;
	if (received->isArray() && static_cast<std::size_t>(index) <=
			received->children().size()) {
		received->children()[static_cast<std::size_t>(index - 1)] =
				fm_value::Value::boolean(true);
	} else if (!received->setMember(fm_value::Value::integer(index),
					   fm_value::Value::boolean(true))) {
		return false;
	}
	changed = true;
	return true;
}

bool clearReturnedPlanting(fm_value::Value &record,
		std::string_view resident_id, std::string_view carried,
		std::int64_t delivery_job_id, bool has_delivery, bool &changed)
{
	changed = false;
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs || !(jobs->isArray() || jobs->isObject()))
		return false;
	std::vector<std::int64_t> ids;
	forEachValue(*jobs, [&](const fm_value::Value &job) {
		if (!job.isObject())
			return;
		const fm_value::Value *id =
				job.getMemberPtr(fm_value::Value::text("id"));
		std::int64_t job_id = 0;
		if (id && integralKey(*id, job_id))
			ids.push_back(job_id);
	});
	for (const std::int64_t job_id : ids) {
		fm_value::Value *job = findJobPtr(record, job_id);
		if (!job || !job->isObject())
			continue;
		const std::string kind = stringField(*job, "kind");
		const bool returning = truthyValue(
				job->getMemberPtr(fm_value::Value::text("returning_seed")));
		const bool replant = kind == "replant";
		const bool crop = kind == "plant_crop" || kind == "plant_wheat";
		if (!returning || !(replant || crop) ||
				stringField(*job, "return_item") != std::string(carried))
			continue;
		if (stringField(*job, "resident") != std::string(resident_id))
			continue;
		std::int64_t return_delivery = 0;
		const fm_value::Value *return_delivery_value =
				job->getMemberPtr(fm_value::Value::text("return_delivery_id"));
		const bool has_return = return_delivery_value &&
				integralKey(*return_delivery_value, return_delivery);
		if (!has_return && has_delivery) {
			fm_value::Value *delivery = findJobPtr(record, delivery_job_id);
			if (!delivery || stringField(*delivery, "kind") != "deliver" ||
					stringField(*delivery, "resident") != std::string(resident_id) ||
					stringField(*delivery, "actor") != stringField(*job, "actor"))
				continue;
			const fm_value::Value *delivery_returning =
					delivery->getMemberPtr(fm_value::Value::text("returning_seed_job"));
			std::int64_t existing_returning = 0;
			if (delivery_returning && integralKey(*delivery_returning,
						existing_returning) && existing_returning != job_id)
				continue;
			if (!job->setMember(fm_value::Value::text("return_delivery_id"),
						fm_value::Value::integer(delivery_job_id)) ||
					!delivery->setMember(fm_value::Value::text("returning_seed_job"),
						fm_value::Value::integer(job_id)))
				continue;
			return_delivery = delivery_job_id;
			changed = true;
		}
		if (!has_delivery || return_delivery != delivery_job_id)
			continue;
		if (replant) {
			fm_value::Value target;
			if (const fm_value::Value *stored =
							job->getMemberPtr(fm_value::Value::text("return_target")))
				target = *stored;
			else if (const fm_value::Value *stockpile =
							record.getMemberPtr(fm_value::Value::text("stockpile")))
				target = *stockpile;
			if (target.isNull())
				continue;
			if (fm_value::Value *delivery = findJobPtr(record, delivery_job_id))
				delivery->removeMember(fm_value::Value::text("returning_seed_job"));
			job->removeMember(fm_value::Value::text("seed_before"));
			job->removeMember(fm_value::Value::text("plant_phase"));
			job->removeMember(fm_value::Value::text("resident"));
			job->removeMember(fm_value::Value::text("returning_seed"));
			job->removeMember(fm_value::Value::text("return_item"));
			job->removeMember(fm_value::Value::text("return_delivery_id"));
			job->removeMember(fm_value::Value::text("return_target"));
			job->setMember(fm_value::Value::text("target"), std::move(target));
		} else {
			removeJob(record, job_id);
		}
		changed = true;
	}
	return true;
}

bool clearVillageFields(fm_value::Value &record,
		const std::vector<std::string> &fields, bool &changed)
{
	changed = false;
	for (const std::string &field : fields) {
		if (record.removeMember(fm_value::Value::text(field)))
			changed = true;
	}
	return true;
}

fm_value::Value *findProjectPtr(fm_value::Value &record,
		const fm_value::Value &project_id)
{
	fm_value::Value *projects =
			record.getMemberPtr(fm_value::Value::text("projects"));
	if (!projects)
		return nullptr;
	if (projects->isObject())
		return projects->getMemberPtr(project_id);
	if (!projects->isArray())
		return nullptr;
	for (fm_value::Value &project : projects->children()) {
		if (!project.isObject())
			continue;
		const fm_value::Value *id =
				project.getMemberPtr(fm_value::Value::text("id"));
		if (id && id->equals(project_id))
			return &project;
	}
	return nullptr;
}

bool setProjectFields(fm_value::Value &record,
		const fm_value::Value &project_id, const fm_value::Value &fields,
		bool &changed)
{
	changed = false;
	if (!fields.isObject())
		return false;
	fm_value::Value *project = findProjectPtr(record, project_id);
	if (!project || !project->isObject())
		return false;
	forEachEntry(fields, [&](const fm_value::Value &key,
								 const fm_value::Value &value) {
		if (!key.isString())
			return;
		if (project->setMember(fm_value::Value::text(key.asString()), value))
			changed = true;
	});
	return true;
}

bool clearProjectFields(fm_value::Value &record,
		const fm_value::Value &project_id,
		const std::vector<std::string> &fields, bool &changed)
{
	changed = false;
	fm_value::Value *project = findProjectPtr(record, project_id);
	if (!project || !project->isObject())
		return false;
	for (const std::string &field : fields) {
		if (project->removeMember(fm_value::Value::text(field)))
			changed = true;
	}
	return true;
}

bool dependencyContains(const fm_value::Value &depends, std::int64_t id)
{
	if (depends.isArray()) {
		for (const fm_value::Value &child : depends.children()) {
			std::int64_t value = 0;
			if (integralKey(child, value) && value == id)
				return true;
		}
		return false;
	}
	if (!depends.isObject())
		return false;
	for (const fm_value::Value &entry : depends.children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		std::int64_t value = 0;
		if (integralKey(entry.children()[1], value) && value == id)
			return true;
	}
	return false;
}

bool removeDependencyId(fm_value::Value &depends, std::int64_t id,
		bool &changed)
{
	changed = false;
	if (depends.isArray()) {
		std::vector<fm_value::Value> &children = depends.children();
		for (std::size_t i = children.size(); i > 0; --i) {
			std::int64_t value = 0;
			if (!integralKey(children[i - 1], value) || value != id)
				continue;
			children.erase(children.begin() + static_cast<std::ptrdiff_t>(i - 1));
			changed = true;
		}
		return true;
	}
	if (!depends.isObject())
		return false;
	std::vector<fm_value::Value> &entries = depends.children();
	for (std::size_t i = entries.size(); i > 0; --i) {
		fm_value::Value &entry = entries[i - 1];
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		std::int64_t value = 0;
		if (!integralKey(entry.children()[1], value) || value != id)
			continue;
		entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i - 1));
		changed = true;
	}
	return true;
}

bool dependencyLinkAllowed(const fm_value::Value &record,
		std::int64_t parent_id, std::int64_t child_id)
{
	if (parent_id == child_id)
		return false;
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	std::map<std::int64_t, const fm_value::Value *> indexed;
	bool valid = true;
	forEachValue(*jobs, [&](const fm_value::Value &job) {
		if (!valid || !job.isObject()) {
			valid = false;
			return;
		}
		const fm_value::Value *id =
				job.getMemberPtr(fm_value::Value::text("id"));
		std::int64_t job_id = 0;
		if (!id || !integralKey(*id, job_id) || indexed.count(job_id)) {
			valid = false;
			return;
		}
		indexed[job_id] = &job;
	});
	if (!valid)
		return false;
	std::map<std::int64_t, const fm_value::Value *>::const_iterator parent =
			indexed.find(parent_id);
	std::map<std::int64_t, const fm_value::Value *>::const_iterator child =
			indexed.find(child_id);
	if (parent == indexed.end() || child == indexed.end())
		return false;
	const fm_value::Value *parent_depends =
			parent->second->getMemberPtr(fm_value::Value::text("depends_on"));
	if (parent_depends && !parent_depends->isNull() &&
			!(parent_depends->isArray() || parent_depends->isObject()))
		return false;
	if (parent_depends && !parent_depends->isNull() &&
			dependencyContains(*parent_depends, child_id))
		return true;
	if (parent_depends && !parent_depends->isNull() &&
			parent_depends->children().size() >= 16)
		return false;
	const fm_value::Value *child_depends =
			child->second->getMemberPtr(fm_value::Value::text("depends_on"));
	if (child_depends && !child_depends->isNull() &&
			!(child_depends->isArray() || child_depends->isObject()))
		return false;
	std::vector<std::int64_t> pending{child_id};
	std::set<std::int64_t> seen;
	while (!pending.empty()) {
		const std::int64_t id = pending.back();
		pending.pop_back();
		if (id == parent_id)
			return false;
		if (!seen.insert(id).second)
			continue;
		std::map<std::int64_t, const fm_value::Value *>::const_iterator job =
				indexed.find(id);
		if (job == indexed.end())
			continue;
		const fm_value::Value *depends =
				job->second->getMemberPtr(fm_value::Value::text("depends_on"));
		if (depends && !(depends->isArray() || depends->isObject()))
			return false;
		if (!depends)
			continue;
		forEachValue(*depends, [&](const fm_value::Value &dependency) {
			std::int64_t dependency_id = 0;
			if (integralKey(dependency, dependency_id))
				pending.push_back(dependency_id);
		});
	}
	return true;
}

bool unlinkJobPrerequisite(fm_value::Value &record,
		std::int64_t parent_id, std::int64_t child_id, bool &changed)
{
	changed = false;
	fm_value::Value *parent = findJobPtr(record, parent_id);
	if (!parent)
		return false;
	fm_value::Value *depends =
			parent->getMemberPtr(fm_value::Value::text("depends_on"));
	if (!depends || depends->isNull())
		return true;
	return removeDependencyId(*depends, child_id, changed);
}

bool retireJobPrerequisite(fm_value::Value &record, std::int64_t job_id,
		std::string_view kind, bool &removed)
{
	removed = false;
	fm_value::Value *job = findJobPtr(record, job_id);
	if (!job || stringField(*job, "kind") != std::string(kind))
		return false;
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs || !(jobs->isArray() || jobs->isObject()))
		return false;
	bool valid = true;
	forEachValueMutable(*jobs, [&](fm_value::Value &parent) {
		if (!valid)
			return;
		fm_value::Value *depends =
				parent.getMemberPtr(fm_value::Value::text("depends_on"));
		if (!depends || depends->isNull())
			return;
		bool changed = false;
		if (!removeDependencyId(*depends, job_id, changed))
			valid = false;
	});
	if (!valid || !removeJob(record, job_id))
		return false;
	removed = true;
	return true;
}

bool numericValue(const fm_value::Value &value, double &out)
{
	if (value.type() == fm_value::Value::Type::Int) {
		out = static_cast<double>(value.asInt());
		return true;
	}
	if (value.type() == fm_value::Value::Type::Double) {
		out = value.asDouble();
		return std::isfinite(out);
	}
	return false;
}

bool validStoredPosition(const fm_value::Value *position)
{
	if (!position || !position->isObject())
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		const fm_value::Value *value =
				position->getMemberPtr(fm_value::Value::text(axis));
		double number = 0;
		if (!value || !numericValue(*value, number) || number < -300000 ||
				number > 300000)
			return false;
	}
	return true;
}

bool validIntegerPosition(const fm_value::Value *position)
{
	if (!position || !position->isObject())
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		const fm_value::Value *value =
				position->getMemberPtr(fm_value::Value::text(axis));
		double number = 0;
		if (!value || !numericValue(*value, number) ||
				std::floor(number) != number || number < -300000 ||
				number > 300000)
			return false;
	}
	return true;
}

bool ensureStockTargetMin(fm_value::Value &record, std::string_view item,
		double needed, bool &changed)
{
	changed = false;
	if (item.empty() || !std::isfinite(needed))
		return false;
	std::int64_t residents = 0;
	if (const fm_value::Value *list = record.getMemberPtr(keyResidents())) {
		if (list->isObject()) {
			forEachEntry(*list, [&](const fm_value::Value &,
									 const fm_value::Value &) { ++residents; });
		}
	}
	fm_value::Value *targets =
			record.getMemberPtr(fm_value::Value::text("stock_targets"));
	if (!targets) {
		record.setMember(fm_value::Value::text("stock_targets"),
				fm_value::Value::object({}));
		targets = record.getMemberPtr(fm_value::Value::text("stock_targets"));
	}
	if (!targets || !targets->isObject())
		return false;
	fm_value::Value *current =
			targets->getMemberPtr(fm_value::Value::text(std::string(item)));
	double base = 0, per_resident = 0;
	bool current_is_object = false, per_valid = false;
	if (current && current->isObject()) {
		current_is_object = true;
		const fm_value::Value *stored_base =
				current->getMemberPtr(fm_value::Value::text("base"));
		const fm_value::Value *stored_per = current->getMemberPtr(
				fm_value::Value::text("per_resident"));
		if (stored_base && !numericValue(*stored_base, base))
			base = 0;
		per_valid = stored_per && numericValue(*stored_per, per_resident);
		if (!per_valid)
			per_resident = 0;
	}
	if (base + per_resident * static_cast<double>(residents) >= needed)
		return true;
	double next_base = std::ceil(
			needed - per_resident * static_cast<double>(residents));
	if (next_base < base)
		next_base = base;
	if (!std::isfinite(next_base) || next_base < 0 ||
			next_base > static_cast<double>(std::numeric_limits<std::int64_t>::max()))
		return false;
	fm_value::Value updated = current_is_object
			? *current
			: fm_value::Value::object({});
	if (!updated.setMember(fm_value::Value::text("base"),
				fm_value::Value::integer(static_cast<std::int64_t>(next_base))))
		return false;
	if (!per_valid &&
			!updated.setMember(fm_value::Value::text("per_resident"),
					fm_value::Value::integer(0)))
		return false;
	if (!targets->setMember(fm_value::Value::text(std::string(item)),
				std::move(updated)))
		return false;
	changed = true;
	return true;
}

bool samePosition(const fm_value::Value *first, const fm_value::Value *second)
{
	if (!first || first->isNull())
		return !second || second->isNull();
	if (!second || !first->isObject() || !second->isObject())
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		const fm_value::Value *left =
				first->getMemberPtr(fm_value::Value::text(axis));
		const fm_value::Value *right =
				second->getMemberPtr(fm_value::Value::text(axis));
		double left_number = 0, right_number = 0;
		if (!left || !right || !numericValue(*left, left_number) ||
				!numericValue(*right, right_number) ||
				left_number != right_number)
			return false;
	}
	return true;
}

bool sameOptionalPosition(const fm_value::Value *first,
		const fm_value::Value *second)
{
	const bool first_absent = !first || first->isNull();
	const bool second_absent = !second || second->isNull();
	if (first_absent || second_absent)
		return first_absent && second_absent;
	return samePosition(first, second);
}

bool sameOptionalValue(const fm_value::Value *first,
		const fm_value::Value *second)
{
	const bool first_absent = !first || first->isNull();
	const bool second_absent = !second || second->isNull();
	if (first_absent || second_absent)
		return first_absent && second_absent;
	return first->equals(*second);
}

std::int64_t expectedParam2(const fm_value::Value &expected)
{
	const fm_value::Value *value =
			expected.getMemberPtr(fm_value::Value::text("param2"));
	std::int64_t param2 = 0;
	if (value && integralKey(*value, param2))
		return param2;
	return 0;
}

bool sameExpected(const fm_value::Value *first, const fm_value::Value *second)
{
	const bool first_absent = !first || first->isNull();
	const bool second_absent = !second || second->isNull();
	if (first_absent || second_absent)
		return first_absent && second_absent;
	if (!first->isObject() || !second->isObject())
		return false;
	return stringField(*first, "name") == stringField(*second, "name") &&
			expectedParam2(*first) == expectedParam2(*second);
}

bool linkJobDependency(fm_value::Value &record, std::int64_t parent_id,
		std::int64_t child_id, bool &changed)
{
	changed = false;
	fm_value::Value *parent = findJobPtr(record, parent_id);
	if (!parent)
		return false;
	fm_value::Value *depends =
			parent->getMemberPtr(fm_value::Value::text("depends_on"));
	if (depends && !depends->isNull() &&
			!(depends->isArray() || depends->isObject()))
		return false;
	if (depends && !depends->isNull() && dependencyContains(*depends, child_id))
		return true;
	if (depends && !depends->isNull() && depends->children().size() >= 16)
		return false;
	if (!depends || depends->isNull()) {
		parent->setMember(fm_value::Value::text("depends_on"),
				fm_value::Value::array({}));
		depends = parent->getMemberPtr(fm_value::Value::text("depends_on"));
		if (!depends)
			return false;
	}
	if (depends->isArray()) {
		depends->children().push_back(fm_value::Value::integer(child_id));
	} else {
		depends->children().push_back(fm_value::Value::array(
				{fm_value::Value::integer(
						 static_cast<std::int64_t>(depends->children().size()) + 1),
						fm_value::Value::integer(child_id)}));
	}
	changed = true;
	return true;
}

bool addJobPrerequisite(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t parent_id, std::string_view parent_resident,
		bool has_parent_resident, std::int64_t &assigned_id, bool &changed,
		std::string &error)
{
	changed = false;
	assigned_id = 0;
	error.clear();
	if (!job.isObject()) {
		error = "invalid prerequisite";
		return false;
	}
	const fm_value::Value *id = job.getMemberPtr(fm_value::Value::text("id"));
	const fm_value::Value *kind = job.getMemberPtr(fm_value::Value::text("kind"));
	const fm_value::Value *target =
			job.getMemberPtr(fm_value::Value::text("target"));
	const fm_value::Value *priority =
			job.getMemberPtr(fm_value::Value::text("priority"));
	const fm_value::Value *depends =
			job.getMemberPtr(fm_value::Value::text("depends_on"));
	std::int64_t priority_number = 0;
	if ((id && !id->isNull()) || !kind || !kind->isString() ||
			!validId(kind->asString().data(), kind->asString().size()) ||
			!validStoredPosition(target) || !priority ||
			!integralKey(*priority, priority_number) || priority_number < 0 ||
			priority_number > 100 || (depends && !depends->isNull())) {
		error = "invalid prerequisite";
		return false;
	}
	if (has_parent_resident) {
		fm_value::Value resident_value;
		if (parent_resident.empty() ||
				!resident(record, parent_resident, resident_value)) {
			error = "invalid prerequisite resident";
			return false;
		}
	}
	if (kind->asString() == "clear_water") {
		const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
		bool reused = false;
		if (jobs) {
			forEachValue(*jobs, [&](const fm_value::Value &candidate) {
				if (reused || !candidate.isObject() ||
						stringField(candidate, "kind") != "clear_water")
					return;
				std::int64_t candidate_id = 0;
				const fm_value::Value *candidate_id_value =
						candidate.getMemberPtr(fm_value::Value::text("id"));
				if (!candidate_id_value ||
						!integralKey(*candidate_id_value, candidate_id) ||
						candidate_id == parent_id)
					return;
				if (!sameOptionalValue(
							candidate.getMemberPtr(fm_value::Value::text("tool_item")),
							job.getMemberPtr(fm_value::Value::text("tool_item"))) ||
						!samePosition(
								candidate.getMemberPtr(fm_value::Value::text("target")),
								target) ||
						!sameOptionalPosition(
								candidate.getMemberPtr(fm_value::Value::text("work_pos")),
								job.getMemberPtr(fm_value::Value::text("work_pos"))) ||
						!sameExpected(
								candidate.getMemberPtr(fm_value::Value::text("expected")),
								job.getMemberPtr(fm_value::Value::text("expected"))))
					return;
				bool linked_changed = false;
				if (!linkJobDependency(record, parent_id, candidate_id,
							linked_changed)) {
					error = "could not link existing cleanup";
					return;
				}
				changed = linked_changed;
				assigned_id = candidate_id;
				reused = true;
			});
		}
		if (reused)
			return true;
		if (!error.empty())
			return false;
	}
	fm_value::Value *parent = findJobPtr(record, parent_id);
	if (!parent) {
		error = "parent job unavailable";
		return false;
	}
	const fm_value::Value *parent_depends =
			parent->getMemberPtr(fm_value::Value::text("depends_on"));
	if (parent_depends && !parent_depends->isNull() &&
			!(parent_depends->isArray() || parent_depends->isObject())) {
		error = "parent job unavailable";
		return false;
	}
	if (has_parent_resident && !emptyStringField(*parent, "resident") &&
			stringField(*parent, "resident") != std::string(parent_resident)) {
		error = "parent assigned to another resident";
		return false;
	}
	std::int64_t next_job = 0;
	if (!appendJob(record, job, assigned_id, next_job)) {
		error = "could not append prerequisite";
		return false;
	}
	if (!dependencyLinkAllowed(record, parent_id, assigned_id)) {
		error = "native dependency graph rejected link";
		return false;
	}
	bool linked_changed = false;
	if (!linkJobDependency(record, parent_id, assigned_id, linked_changed)) {
		error = "could not link prerequisite";
		return false;
	}
	if (has_parent_resident) {
		parent = findJobPtr(record, parent_id);
		if (!parent ||
				!parent->setMember(fm_value::Value::text("resident"),
						fm_value::Value::text(std::string(parent_resident)))) {
			error = "could not assign prerequisite resident";
			return false;
		}
	}
	changed = true;
	return true;
}

bool enqueueJob(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t &assigned_id, std::string &error)
{
	assigned_id = 0;
	error.clear();
	if (!job.isObject()) {
		error = "invalid job";
		return false;
	}
	const fm_value::Value *id = job.getMemberPtr(fm_value::Value::text("id"));
	const fm_value::Value *kind = job.getMemberPtr(fm_value::Value::text("kind"));
	const fm_value::Value *target =
			job.getMemberPtr(fm_value::Value::text("target"));
	const fm_value::Value *priority =
			job.getMemberPtr(fm_value::Value::text("priority"));
	const fm_value::Value *role = job.getMemberPtr(fm_value::Value::text("role"));
	std::int64_t priority_number = 0;
	if ((id && !id->isNull()) || !kind || !kind->isString() ||
			!validId(kind->asString().data(), kind->asString().size()) ||
			!role || !role->isString() ||
			!validId(role->asString().data(), role->asString().size()) ||
			!validIntegerPosition(target) || !priority ||
			!integralKey(*priority, priority_number) || priority_number < 0 ||
			priority_number > 100) {
		error = "invalid job";
		return false;
	}
	std::int64_t next_job = 0;
	if (!appendJob(record, job, assigned_id, next_job)) {
		error = "job limit reached";
		return false;
	}
	return true;
}

bool samePositionNear(const fm_value::Value *first,
		const fm_value::Value *second, double tolerance)
{
	if (!first || !second || !first->isObject() || !second->isObject())
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		const fm_value::Value *left =
				first->getMemberPtr(fm_value::Value::text(axis));
		const fm_value::Value *right =
				second->getMemberPtr(fm_value::Value::text(axis));
		double left_number = 0, right_number = 0;
		if (!left || !right || !numericValue(*left, left_number) ||
				!numericValue(*right, right_number) ||
				std::fabs(left_number - right_number) > tolerance)
			return false;
	}
	return true;
}

bool guestBedReserved(const fm_value::Value &record,
		const fm_value::Value *bed, bool has_now, double now)
{
	if (!bed)
		return false;
	const fm_value::Value *beds =
			record.getMemberPtr(fm_value::Value::text("beds"));
	const fm_value::Value *reservations =
			record.getMemberPtr(fm_value::Value::text("guest_bed_reservations"));
	if (!beds || !beds->isObject() || !reservations ||
			!reservations->isObject())
		return false;
	bool reserved = false;
	forEachEntry(*beds, [&](const fm_value::Value &bed_id,
								 const fm_value::Value &candidate) {
		if (reserved || !candidate.isObject() ||
				!samePositionNear(
						candidate.getMemberPtr(fm_value::Value::text("pos")), bed,
						0.01))
			return;
		const fm_value::Value *reservation = reservations->getMemberPtr(bed_id);
		if (!reservation || !reservation->isObject())
			return;
		const fm_value::Value *player =
				reservation->getMemberPtr(fm_value::Value::text("player"));
		const fm_value::Value *id =
				reservation->getMemberPtr(fm_value::Value::text("id"));
		const fm_value::Value *expires =
				reservation->getMemberPtr(fm_value::Value::text("expires"));
		if (!player || !player->isString() || player->asString().empty())
			return;
		if (has_now) {
			std::int64_t reservation_id = 0;
			double expiry = 0;
			if (!id || !integralKey(*id, reservation_id) || !expires ||
					!numericValue(*expires, expiry) || expiry <= now)
				return;
		}
		reserved = true;
	});
	return reserved;
}

std::string generatedResidentName(const fm_value::Value &record,
		const fm_value::Value *residents, std::string_view resident_id)
{
	static const char *const given_names[] = {
		"Ada", "Amir", "Anika", "Bo", "Clara", "Dara", "Eli", "Farah",
		"Hana", "Ivo", "Jonas", "Kira", "Lea", "Milan", "Nora", "Omar",
		"Pavel", "Rina", "Sam", "Tomas", "Uma", "Vera", "Yara", "Zane",
	};
	static const char *const family_names[] = {
		"Arden", "Bauer", "Chen", "Dalen", "Elias", "Falk", "Grove", "Hale",
		"Ivers", "Jansen", "Kovac", "Linden", "Moreau", "Novak", "Ortega", "Petrov",
		"Quinn", "Reed", "Sato", "Turner", "Upton", "Vale", "Wong", "Young",
	};
	constexpr std::int64_t given_count =
			static_cast<std::int64_t>(sizeof(given_names) / sizeof(given_names[0]));
	constexpr std::int64_t family_count = static_cast<std::int64_t>(
			sizeof(family_names) / sizeof(family_names[0]));
	constexpr std::int64_t total = given_count * family_count;
	std::uint64_t hash = 5381;
	auto hash_text = [&](std::string_view text) {
		for (const unsigned char byte : text)
			hash = (hash * 33 + byte) % 2147483647ULL;
		hash = (hash * 33 + 124) % 2147483647ULL;
	};
	hash_text(stringField(record, "id"));
	hash_text(resident_id);
	const std::int64_t start = static_cast<std::int64_t>(hash % total);
	for (std::int64_t offset = 0; offset < total; ++offset) {
		const std::int64_t index = (start + offset) % total;
		const std::string candidate =
				std::string(given_names[index / family_count]) + " " +
				family_names[index % family_count];
		bool used = false;
		if (residents && residents->isObject()) {
			forEachEntry(*residents, [&](const fm_value::Value &id,
										   const fm_value::Value &resident) {
				if (used || !id.isString() ||
						id.asString() == std::string(resident_id))
					return;
				if (resident.isObject() &&
						stringField(resident, "name") == candidate)
					used = true;
			});
		}
		if (!used)
			return candidate;
	}
	return "Resident " + std::string(resident_id);
}

bool addResident(fm_value::Value &record, std::string_view resident_id,
		const fm_value::Value &bed, bool homeless, std::string_view role,
		bool has_now, double now, std::string &error)
{
	error.clear();
	if (!validId(resident_id.data(), resident_id.size()) ||
			!validId(role.data(), role.size())) {
		error = "invalid resident";
		return false;
	}
	const fm_value::Value *bed_value = bed.isNull() ? nullptr : &bed;
	if (homeless) {
		if (bed_value)
			error = "invalid resident";
	} else if (!validIntegerPosition(bed_value)) {
		error = "invalid resident";
	}
	if (!error.empty())
		return false;
	fm_value::Value *residents = record.getMemberPtr(keyResidents());
	if (!residents || !residents->isObject()) {
		error = "village storage unavailable";
		return false;
	}
	if (residents->getMemberPtr(fm_value::Value::text(std::string(resident_id)))) {
		error = "resident already exists";
		return false;
	}
	if (bed_value && guestBedReserved(record, bed_value, has_now, now)) {
		error = "bed is booked by a visitor";
		return false;
	}
	std::int64_t count = 0;
	bool bed_used = false;
	forEachEntry(*residents, [&](const fm_value::Value &,
									   const fm_value::Value &resident) {
		++count;
		if (bed_used || !bed_value || !resident.isObject())
			return;
		const fm_value::Value *existing =
				resident.getMemberPtr(fm_value::Value::text("bed"));
		if (existing && !existing->isNull() &&
				samePosition(existing, bed_value))
			bed_used = true;
	});
	if (bed_used) {
		error = "bed already assigned";
		return false;
	}
	if (count >= 128) {
		error = "resident limit reached";
		return false;
	}
	const std::string name = generatedResidentName(record, residents, resident_id);
	fm_value::Value resident = fm_value::Value::object({
		fm_value::Value::array({fm_value::Value::text("role"),
				fm_value::Value::text(std::string(role))}),
		fm_value::Value::array({fm_value::Value::text("name"),
				fm_value::Value::text(name)}),
	});
	if (bed_value &&
			!resident.setMember(fm_value::Value::text("bed"), *bed_value)) {
		error = "invalid resident";
		return false;
	}
	if (!residents->setMember(fm_value::Value::text(std::string(resident_id)),
				std::move(resident))) {
		error = "village storage unavailable";
		return false;
	}
	return true;
}

bool clearResidentFields(fm_value::Value &record, std::string_view resident_id,
		const std::vector<std::string> &fields)
{
	fm_value::Value *residents = record.getMemberPtr(keyResidents());
	if (!residents || !residents->isObject())
		return false;
	fm_value::Value *resident = nullptr;
	for (fm_value::Value &entry : residents->children()) {
		if (!entry.isArray() || entry.children().size() != 2)
			continue;
		const fm_value::Value &key = entry.children()[0];
		if (key.isString() && key.asString() == std::string(resident_id)) {
			resident = &entry.children()[1];
			break;
		}
	}
	if (!resident || !resident->isObject())
		return false;
	for (const std::string &field : fields)
		resident->removeMember(fm_value::Value::text(field));
	return true;
}

bool appendJobToSource(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t source_id, std::string_view resident_id,
		std::string_view actor, std::int64_t &assigned_id,
		std::int64_t &next_job)
{
	fm_value::Value *source = findJobPtr(record, source_id);
	if (!source || !source->isObject())
		return false;
	const std::string kind = stringField(*source, "kind");
	const std::string output = kind == "process"
			? stringField(*source, "processed")
			: (kind == "cook" && stringField(*source, "phase") == "to_stock"
						  ? stringField(*source, "output")
						  : std::string());
	if (output.empty() || stringField(*source, "resident") != std::string(resident_id) ||
			stringField(*source, "actor") != std::string(actor))
		return false;
	fm_value::Value *depends =
			source->getMemberPtr(fm_value::Value::text("depends_on"));
	if (depends && !(depends->isArray() || depends->isObject()))
		return false;
	if (depends && depends->children().size() >= 16)
		return false;
	fm_value::Value stored = job;
	if (!stored.setMember(fm_value::Value::text("source_job_id"),
				fm_value::Value::integer(source_id)))
		return false;
	if (!appendJob(record, stored, assigned_id, next_job))
		return false;
	source = findJobPtr(record, source_id);
	if (!source)
		return false;
	source->setMember(fm_value::Value::text("delivery_job_id"),
			fm_value::Value::integer(assigned_id));
	depends = source->getMemberPtr(fm_value::Value::text("depends_on"));
	if (!depends) {
		source->setMember(fm_value::Value::text("depends_on"),
				fm_value::Value::array({}));
		depends = source->getMemberPtr(fm_value::Value::text("depends_on"));
	}
	if (!depends)
		return false;
	if (depends->isArray()) {
		depends->children().push_back(fm_value::Value::integer(assigned_id));
	} else {
		depends->children().push_back(fm_value::Value::array(
				{fm_value::Value::integer(
						 static_cast<std::int64_t>(depends->children().size()) + 1),
						fm_value::Value::integer(assigned_id)}));
	}
	return true;
}

bool villageFields(const fm_value::Value &record,
		const std::vector<std::string> &fields, fm_value::Value &out)
{
	if (!record.isObject())
		return false;
	std::vector<fm_value::Value> entries;
	for (const std::string &field : fields) {
		fm_value::Value value;
		if (!record.getMember(fm_value::Value::text(field), value))
			continue;
		entries.push_back(fm_value::Value::array(
				{fm_value::Value::text(field), std::move(value)}));
	}
	if (entries.empty())
		return false;
	out = fm_value::Value::object(std::move(entries));
	return true;
}

bool jobId(const fm_value::Value &record, std::string_view kind,
		std::string_view field1, const fm_value::Value &value1,
		std::string_view field2, const fm_value::Value &value2,
		std::int64_t &out)
{
	const fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	bool found = false;
	forEachValue(*jobs, [&](const fm_value::Value &job) {
		if (found || !job.isObject() ||
				stringField(job, "kind") != std::string(kind))
			return;
		fm_value::Value first, second, id;
		if (!job.getMember(fm_value::Value::text(std::string(field1)), first) ||
				!first.equals(value1))
			return;
		if (!field2.empty() &&
				(!job.getMember(fm_value::Value::text(std::string(field2)), second) ||
						!second.equals(value2)))
			return;
		if (!job.getMember(fm_value::Value::text("id"), id) ||
				!integralKey(id, out))
			return;
		found = true;
	});
	return found;
}

bool refreshNeedPriorities(fm_value::Value &record,
		const fm_value::Value &urgency, const fm_value::Value &leased,
		const fm_value::Value &food_tools, const fm_value::Value &meal_values,
		bool &changed)
{
	changed = false;
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	std::int64_t food_priority = 0;
	const bool has_food = mapPriority(urgency, "__food", food_priority);
	forEachValueMutable(*jobs, [&](fm_value::Value &job) {
		if (!job.isObject())
			return;
		std::int64_t job_id = 0;
		const fm_value::Value *id =
				job.getMemberPtr(fm_value::Value::text("id"));
		if (!id || !integralKey(*id, job_id))
			return;
		const std::string kind = stringField(job, "kind");
		const bool leased_job = containsId(leased, job_id);
		const std::string crop_seed = stringField(job, "crop_seed");
		const std::string managed = stringField(job, "managed_adapter");
		const std::string tool = stringField(job, "tool");
		const bool food_farm = kind == "plant_wheat" || kind == "fetch_wheat_seed" ||
				(kind == "prepare_soil" &&
						(crop_seed.empty() || crop_seed == "farming:seed_wheat")) ||
				(kind == "fetch_tool" &&
						food_tools.getMemberPtr(fm_value::Value::text(tool)) != nullptr) ||
				(kind == "gather" && managed == "wheat");
		const bool resident_empty = emptyStringField(job, "resident");
		if ((leased_job && kind != "gather") ||
				(!resident_empty && !food_farm && kind != "gather"))
			return;
		std::int64_t priority = 0;
		bool has_priority = false;
		if (kind == "gather") {
			const fm_value::Value *expected =
					job.getMemberPtr(fm_value::Value::text("expected"));
			if (expected && expected->isObject()) {
				std::string name = stringField(job, "drop_name");
				if (name.empty())
					name = stringField(*expected, "name");
				has_priority = mapPriority(urgency, name, priority);
			}
			if (managed == "wheat" && has_food) {
				if (!has_priority || food_priority > priority) {
					priority = food_priority;
					has_priority = true;
				}
			}
			if (stringField(job, "harvest_phase") == "harvested") {
				priority = 100;
				has_priority = true;
			}
		} else if (food_farm || kind == "cook") {
			if (has_food) {
				priority = food_priority;
				has_priority = true;
			}
		} else if (kind == "process") {
			const std::string output = stringField(job, "output");
			has_priority = mapPriority(urgency, output, priority);
			bool food_chain = isFoodName(output, meal_values) ||
					isFoodName(stringField(job, "input"), meal_values);
			if (!food_chain) {
				const fm_value::Value *inputs =
						job.getMemberPtr(fm_value::Value::text("inputs"));
				if (inputs && inputs->isObject()) {
					for (const fm_value::Value &entry : inputs->children()) {
						if (!entry.isArray() || entry.children().size() != 2 ||
								!entry.children()[0].isString())
							continue;
						if (isFoodName(entry.children()[0].asString(), meal_values)) {
							food_chain = true;
							break;
						}
					}
				}
			}
			if (food_chain && has_food) {
				if (!has_priority || food_priority > priority) {
					priority = food_priority;
					has_priority = true;
				}
			}
		}
		if (!has_priority)
			return;
		std::int64_t current = 0;
		const fm_value::Value *stored =
				job.getMemberPtr(fm_value::Value::text("priority"));
		if (stored && integralKey(*stored, current) && current == priority)
			return;
		job.setMember(fm_value::Value::text("priority"),
				fm_value::Value::integer(priority));
		changed = true;
	});
	return true;
}

bool updateGatherPriorities(fm_value::Value &record, std::string_view area_id,
		const fm_value::Value &priorities, bool &changed)
{
	changed = false;
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs)
		return false;
	bool ok = true;
	forEachValueMutable(*jobs, [&](fm_value::Value &job) {
		if (!ok || !job.isObject() || stringField(job, "kind") != "gather" ||
				stringField(job, "area_id") != std::string(area_id))
			return;
		fm_value::Value *expected =
				job.getMemberPtr(fm_value::Value::text("expected"));
		if (!expected || !expected->isObject())
			return;
		std::string item = stringField(job, "drop_name");
		if (item.empty())
			item = stringField(*expected, "name");
		if (item.empty())
			return;
		std::int64_t priority = 0;
		if (stringField(job, "harvest_phase") == "harvested") {
			priority = 100;
		} else {
			const fm_value::Value *value =
					priorities.getMemberPtr(fm_value::Value::text(item));
			if (!value || !integralKey(*value, priority) || priority < 0 ||
					priority > 100)
				return;
		}
		const fm_value::Value *current =
				job.getMemberPtr(fm_value::Value::text("priority"));
		std::int64_t current_priority = 0;
		if (current && integralKey(*current, current_priority) &&
				current_priority == priority)
			return;
		job.setMember(fm_value::Value::text("priority"),
				fm_value::Value::integer(priority));
		changed = true;
	});
	return ok;
}

bool appendJobUnique(fm_value::Value &record, const fm_value::Value &job,
		std::string_view unique_field, const fm_value::Value &unique_value,
		std::int64_t &assigned_id, std::int64_t &next_job)
{
	if (jobFieldValueExists(record, unique_field, unique_value))
		return false;
	return appendJob(record, job, assigned_id, next_job);
}

bool appendJob(fm_value::Value &record, const fm_value::Value &job,
		std::int64_t &assigned_id, std::int64_t &next_job)
{
	if (!record.isObject() || !job.isObject())
		return false;
	fm_value::Value *jobs = record.getMemberPtr(keyJobs());
	if (!jobs || !normalizeJobList(*jobs))
		return false;
	const fm_value::Value *next_value = record.getMemberPtr(keyNextJob());
	if (!next_value || !isIntegral(*next_value))
		return false;
	const std::int64_t current = next_value->asInt();
	if (current < 1 || current >= 2147483647)
		return false;
	if (jobs->children().size() >= 4096)
		return false;
	assigned_id = current;
	fm_value::Value stored = job;
	if (!stored.setMember(
				fm_value::Value::text("id"), fm_value::Value::integer(assigned_id)))
		return false;
	jobs->children().push_back(std::move(stored));
	next_job = assigned_id + 1;
	return record.setMember(keyNextJob(), fm_value::Value::integer(next_job));
}

bool stockPendingSlots(const fm_value::Value &record, std::string_view except_resident,
		std::optional<std::int64_t> except_job, fm_value::Value &locked_out,
		fm_value::Value &sapling_out, fm_value::Value &hard_out)
{
	std::map<std::int64_t, bool> locked, hard;
	std::map<std::int64_t, std::int64_t> saplings;
	auto mark = [&](std::int64_t slot, bool hard_lock) {
		if (slot < 1 || slot > 32)
			return;
		locked[slot] = true;
		if (hard_lock)
			hard[slot] = true;
	};
	auto markIndexField = [&](const fm_value::Value &object, const char *field,
									 bool hard_lock) {
		const fm_value::Value *value =
				object.getMemberPtr(fm_value::Value::text(field));
		std::int64_t slot = 0;
		if (value && integralKey(*value, slot))
			mark(slot, hard_lock);
	};

	if (const fm_value::Value *residents = record.getMemberPtr(keyResidents())) {
		forEachEntry(*residents, [&](const fm_value::Value &key,
											const fm_value::Value &resident) {
			if (!except_resident.empty() && key.isString() &&
					key.asString() == std::string(except_resident))
				return;
			if (!resident.isObject())
				return;
			if (const fm_value::Value *transfer =
							resident.getMemberPtr(fm_value::Value::text("transfer"));
					transfer && transfer->isObject())
				markIndexField(*transfer, "index", true);
		});
	}

	if (const fm_value::Value *jobs = record.getMemberPtr(keyJobs())) {
		forEachValue(*jobs, [&](const fm_value::Value &job) {
			if (!job.isObject())
				return;
			const bool process = stringField(job, "kind") == "process";
			const bool processing = truthy(
					job.getMemberPtr(fm_value::Value::text("processing_phase")));
			const bool processed = truthy(
					job.getMemberPtr(fm_value::Value::text("processed")));
			if (process && processing && !processed) {
				if (const fm_value::Value *slots =
								job.getMemberPtr(fm_value::Value::text("slots"))) {
					forEachEntry(*slots, [&](const fm_value::Value &key,
										   const fm_value::Value &) {
						std::int64_t slot = 0;
						if (integralKey(key, slot))
							mark(slot, true);
					});
				}
				if (const fm_value::Value *output = job.getMemberPtr(
							fm_value::Value::text("output_slot"));
						output && output->isObject())
					markIndexField(*output, "index", true);
			}

			std::int64_t job_id_value = 0;
			const fm_value::Value *id =
					job.getMemberPtr(fm_value::Value::text("id"));
			const bool excluded = except_job && id && integralKey(*id, job_id_value) &&
					job_id_value == *except_job;
			const bool seed_before = truthy(
					job.getMemberPtr(fm_value::Value::text("seed_before")));
			if (excluded || seed_before)
				return;
			const fm_value::Value *reservation = job.getMemberPtr(
					fm_value::Value::text("sapling_reservation"));
			if (!reservation || !reservation->isObject())
				return;
			std::int64_t slot = 0;
			const fm_value::Value *index =
					reservation->getMemberPtr(fm_value::Value::text("index"));
			const fm_value::Value *name =
					reservation->getMemberPtr(fm_value::Value::text("name"));
			const fm_value::Value *count =
					reservation->getMemberPtr(fm_value::Value::text("count"));
			if (!index || !integralKey(*index, slot) || !name || !name->isString() ||
					!count || !integralKey(*count, job_id_value) || job_id_value < 1)
				return;
			mark(slot, false);
			saplings[slot] += job_id_value;
		});
	}

	if (const fm_value::Value *operations =
					record.getMemberPtr(fm_value::Value::text("operations"))) {
		forEachValue(*operations, [&](const fm_value::Value &operation) {
			if (!operation.isObject())
				return;
			const bool prepared = stringField(operation, "phase") == "prepared";
			const std::string kind = stringField(operation, "kind");
			const bool modern = kind == "shop_purchase" || kind == "shop_sale" ||
					kind == "player_delivery";
			bool legacy = false;
			if (kind.empty()) {
				const fm_value::Value *delivered = operation.getMemberPtr(
						fm_value::Value::text("delivered"));
				const fm_value::Value *slot =
						operation.getMemberPtr(fm_value::Value::text("slot"));
				std::int64_t ignored = 0;
				legacy = delivered && delivered->isString() && slot &&
						integralKey(*slot, ignored);
			}
			if (!prepared || !(modern || legacy))
				return;
			if (const fm_value::Value *changes = operation.getMemberPtr(
						fm_value::Value::text("stock_changes"));
					changes && changes->isObject()) {
				forEachEntry(*changes, [&](const fm_value::Value &key,
										  const fm_value::Value &) {
					std::int64_t slot = 0;
					if (integralKey(key, slot))
						mark(slot, true);
				});
			} else {
				markIndexField(operation, "slot", true);
				markIndexField(operation, "reward_slot", true);
			}
		});
	}

	locked_out = boolMapObject(locked);
	sapling_out = countMapObject(saplings);
	hard_out = boolMapObject(hard);
	return true;
}

bool Store::job(const std::string &id, std::int64_t job_id,
		fm_value::Value &out, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::job(record, job_id, out)) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	return true;
}
bool Store::stockPendingSlots(const std::string &id,
		std::string_view except_resident,
		std::optional<std::int64_t> except_job, fm_value::Value &locked,
		fm_value::Value &sapling_counts, fm_value::Value &hard_locked,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	return ::fm_village::stockPendingSlots(record, except_resident, except_job,
			locked, sapling_counts, hard_locked);
}
bool Store::appendJob(const std::string &id, const fm_value::Value &job,
		std::int64_t &assigned_id, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	std::int64_t next_job = 0;
	if (!::fm_village::appendJob(record, job, assigned_id, next_job)) {
		if (error)
			*error = "job append failed";
		return false;
	}
	return save(record, error);
}
bool Store::appendJobUnique(const std::string &id, const fm_value::Value &job,
		std::string_view unique_field, const fm_value::Value &unique_value,
		std::int64_t &assigned_id, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (jobFieldValueExists(record, unique_field, unique_value)) {
		if (error)
			*error = "field site already queued";
		return false;
	}
	std::int64_t next_job = 0;
	if (!::fm_village::appendJob(record, job, assigned_id, next_job)) {
		if (error)
			*error = "job limit reached";
		return false;
	}
	return save(record, error);
}
bool Store::updateGatherPriorities(const std::string &id,
		std::string_view area_id, const fm_value::Value &priorities,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::updateGatherPriorities(record, area_id, priorities,
				changed)) {
		if (error)
			*error = "gather priority update failed";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::setStockTargets(const std::string &id,
		const fm_value::Value &targets, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::setStockTargets(record, targets)) {
		if (error)
			*error = "invalid targets";
		return false;
	}
	return save(record, error);
}
bool Store::create(const std::string &id, const fm_value::Value &meeting,
		const fm_value::Value &stockpile, std::string *error) const
{
	if (!m_database) {
		if (error)
			*error = "village storage unavailable";
		return false;
	}
	if (exists(id)) {
		if (error)
			*error = "village already exists";
		return false;
	}
	fm_value::Value record;
	if (!::fm_village::createRecord(record, id, meeting, stockpile)) {
		if (error)
			*error = "invalid village";
		return false;
	}
	return save(record, error);
}
bool Store::setResourceAreas(const std::string &id,
		const fm_value::Value &areas, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::setResourceAreas(record, areas)) {
		if (error)
			*error = "invalid areas";
		return false;
	}
	return save(record, error);
}
bool Store::removeJobsByField(const std::string &id, std::string_view field,
		const fm_value::Value &value, std::string_view absent_field,
		fm_value::Value &removed_ids, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool blocked = false;
	if (!::fm_village::removeJobsByField(record, field, value, absent_field,
				removed_ids, blocked)) {
		if (error)
			*error = blocked ? "harvest already started and needs reconciliation"
							 : "job removal failed";
		return false;
	}
	if (!removed_ids.isArray() || removed_ids.children().empty())
		return true;
	return save(record, error);
}
bool Store::refreshNeedPriorities(const std::string &id,
		const fm_value::Value &urgency, const fm_value::Value &leased,
		const fm_value::Value &food_tools, const fm_value::Value &meal_values,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::refreshNeedPriorities(record, urgency, leased, food_tools,
				meal_values, changed)) {
		if (error)
			*error = "need priority update failed";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::hasJobField(const std::string &id, std::string_view kind,
		std::string_view field, const fm_value::Value &value,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	return ::fm_village::hasJobField(record, kind, field, value);
}

bool Store::jobCount(const std::string &id, std::int64_t &count,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::jobCount(record, count)) {
		if (error)
			*error = "job queue unavailable";
		return false;
	}
	return true;
}
bool Store::addResident(const std::string &id,
		std::string_view resident_id, const fm_value::Value &bed, bool homeless,
		std::string_view role, bool has_now, double now,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	std::string local_error;
	if (!::fm_village::addResident(record, resident_id, bed, homeless, role,
				has_now, now, local_error)) {
		if (error)
			*error = local_error.empty() ? "invalid resident" : local_error;
		return false;
	}
	return save(record, error);
}
bool Store::ensureStockTargetMin(const std::string &id,
		std::string_view item, double needed, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::ensureStockTargetMin(record, item, needed, changed)) {
		if (error)
			*error = "invalid stock target";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::jobs(const std::string &id,
		const std::vector<std::string> &fields, fm_value::Value &out,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::jobFieldsList(record, fields, out)) {
		if (error)
			*error = "job queue unavailable";
		return false;
	}
	return true;
}
bool Store::markExhaustedAutoQuarry(const std::string &id,
		std::string_view area_id, bool &added, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	added = false;
	if (!::fm_village::markExhaustedAutoQuarry(record, area_id, added)) {
		if (error)
			*error = "automatic quarry unavailable";
		return false;
	}
	if (!added)
		return true;
	return save(record, error);
}
bool Store::reconcileRegisteredCropPlant(const std::string &id,
		std::int64_t job_id, std::string_view action, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::reconcileRegisteredCropPlant(record, job_id, action)) {
		if (error)
			*error = "crop recovery action unavailable";
		return false;
	}
	return save(record, error);
}
bool Store::markPerimeterSalvage(const std::string &id,
		const fm_value::Value &receipt, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::markPerimeterSalvage(record, receipt, changed)) {
		if (error)
			*error = "invalid perimeter salvage receipt";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::clearReturnedPlanting(const std::string &id,
		std::string_view resident_id, std::string_view carried,
		std::int64_t delivery_job_id, bool has_delivery,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::clearReturnedPlanting(record, resident_id, carried,
				delivery_job_id, has_delivery, changed)) {
		if (error)
			*error = "could not clear returned planting";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::clearVillageFields(const std::string &id,
		const std::vector<std::string> &fields, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::clearVillageFields(record, fields, changed)) {
		if (error)
			*error = "could not clear village fields";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::setProjectFields(const std::string &id,
		const fm_value::Value &project_id, const fm_value::Value &fields,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::setProjectFields(record, project_id, fields, changed)) {
		if (error)
			*error = "project unavailable";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::clearProjectFields(const std::string &id,
		const fm_value::Value &project_id,
		const std::vector<std::string> &fields, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::clearProjectFields(record, project_id, fields, changed)) {
		if (error)
			*error = "project unavailable";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::resident(const std::string &id, std::string_view resident_id,
		fm_value::Value &out, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::resident(record, resident_id, out)) {
		if (error)
			*error = "resident unavailable";
		return false;
	}
	return true;
}
bool Store::appendJobDependent(const std::string &id,
		const fm_value::Value &job, std::int64_t parent_id,
		std::string_view resident_id, std::int64_t &assigned_id,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	std::int64_t next_job = 0;
	if (!::fm_village::appendJobDependent(record, job, parent_id, resident_id,
				assigned_id, next_job)) {
		if (error)
			*error = "planting job cannot accept seed prerequisite";
		return false;
	}
	return save(record, error);
}
bool Store::linkJobPrerequisite(const std::string &id,
		std::int64_t parent_id, std::int64_t child_id,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::dependencyLinkAllowed(record, parent_id, child_id)) {
		if (error)
			*error = "invalid prerequisite";
		return false;
	}
	bool changed = false;
	if (!::fm_village::linkJobDependency(record, parent_id, child_id,
				changed)) {
		if (error)
			*error = "prerequisite link failed";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::unlinkJobPrerequisite(const std::string &id,
		std::int64_t parent_id, std::int64_t child_id,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	if (!::fm_village::unlinkJobPrerequisite(record, parent_id, child_id,
				changed)) {
		if (error)
			*error = "invalid prerequisite";
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::retireJobPrerequisite(const std::string &id,
		std::int64_t job_id, std::string_view kind,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool removed = false;
	if (!::fm_village::retireJobPrerequisite(record, job_id, kind, removed)) {
		if (error)
			*error = "job unavailable";
		return false;
	}
	if (!removed)
		return false;
	return save(record, error);
}
bool Store::addJobPrerequisite(const std::string &id,
		const fm_value::Value &job, std::int64_t parent_id,
		std::string_view parent_resident, bool has_parent_resident,
		std::int64_t &assigned_id, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	bool changed = false;
	std::string local_error;
	if (!::fm_village::addJobPrerequisite(record, job, parent_id, parent_resident,
				has_parent_resident, assigned_id, changed, local_error)) {
		if (error)
			*error = local_error.empty() ? "invalid prerequisite" : local_error;
		return false;
	}
	if (!changed)
		return true;
	return save(record, error);
}
bool Store::enqueue(const std::string &id, const fm_value::Value &job,
		std::int64_t &assigned_id, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	std::string local_error;
	if (!::fm_village::enqueueJob(record, job, assigned_id, local_error)) {
		if (error)
			*error = local_error.empty() ? "invalid job" : local_error;
		return false;
	}
	return save(record, error);
}
bool Store::setVillageFields(const std::string &id,
		const fm_value::Value &fields, std::string *error) const
{
	if (!fields.isObject()) {
		if (error)
			*error = "invalid village fields";
		return false;
	}
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	for (const fm_value::Value &entry : fields.children()) {
		if (!entry.isArray() || entry.children().size() != 2 ||
				!entry.children()[0].isKey() ||
				!record.setMember(entry.children()[0], entry.children()[1])) {
			if (error)
				*error = "invalid village field";
			return false;
		}
	}
	return save(record, error);
}
bool Store::clearResidentFields(const std::string &id,
		std::string_view resident_id, const std::vector<std::string> &fields,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::clearResidentFields(record, resident_id, fields)) {
		if (error)
			*error = "resident unavailable";
		return false;
	}
	return save(record, error);
}
bool Store::appendJobToSource(const std::string &id,
		const fm_value::Value &job, std::int64_t source_id,
		std::string_view resident_id, std::string_view actor,
		std::int64_t &assigned_id, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	std::int64_t next_job = 0;
	if (!::fm_village::appendJobToSource(record, job, source_id, resident_id,
				actor, assigned_id, next_job)) {
		if (error)
			*error = "production source unavailable";
		return false;
	}
	return save(record, error);
}
bool Store::fields(const std::string &id,
		const std::vector<std::string> &fields, fm_value::Value &out,
		std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	if (!::fm_village::villageFields(record, fields, out)) {
		if (error)
			*error = "village fields unavailable";
		return false;
	}
	return true;
}
bool Store::jobId(const std::string &id, std::string_view kind,
		std::string_view field1, const fm_value::Value &value1,
		std::string_view field2, const fm_value::Value &value2,
		std::int64_t &out, std::string *error) const
{
	fm_value::Value record;
	if (!load(id, record, error))
		return false;
	return ::fm_village::jobId(record, kind, field1, value1, field2, value2, out);
}
} // namespace fm_village
