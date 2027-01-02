// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "settings.h"
#include "exceptions.h"
#include "convert_json.h"
#include "filesys.h"
#include "log.h"
#include "threading/mutex_auto_lock.h"
#include <exception>
#include <fstream>
#include <sstream>

Json::Reader json_reader;

SettingsPtr Settings::getGroup(const std::string &name) const
{
	const SettingsEntry &entry = getEntry(name);
	if (!entry.is_group)
		throw SettingNotFoundException("Setting [" + name + "] is not a group.");
	return entry.group;
}

pos_t Settings::getPos(const std::string &name) const
{
	return stoi(get(name));
}

bool Settings::getGroupNoEx(const std::string &name, SettingsPtr &val) const
{
	try {
		val = getGroup(name);
		return true;
	} catch (SettingNotFoundException &e) {
		return false;
	}
}

bool Settings::getFloatNoEx(const std::string &name, double &val) const
{
	try {
		val = getFloat(name);
		return true;
	} catch (SettingNotFoundException &e) {
		return false;
	}
}

bool Settings::getPosNoEx(const std::string &name, pos_t &val) const
{
#if USE_POS32
	return getS32NoEx(name, val);
#else
	return getS16NoEx(name, val);
#endif
}

bool Settings::setPos(const std::string &name, pos_t value)
{
	return set(name, itos(value));
}

bool Settings::setU64(const std::string &name, uint64_t value)
{
	std::ostringstream os;
	os << value;
	return set(name, os.str());
}

Json::Value Settings::getJson(const std::string &name, const Json::Value &def) const
{
	{
		MutexAutoLock lock(m_mutex);
		if (!m_json[name].empty() || m_json[name].isObject() || m_json[name].isArray())
			return m_json.get(name, def);
	}

	//todo: remove later:

	Json::Value root;
	SettingsPtr group = nullptr;
	if (getGroupNoEx(name, group)) {
		group->toJson(root);
		return root;
	}

	std::string value;
	getNoEx(name, value);
	if (value.empty())
		return def;
	if (!json_reader.parse(value, root)) {
		errorstream << "Failed to parse json conf var [" << name << "]='" << value
					<< "' : " << json_reader.getFormattedErrorMessages() << std::endl;
	}
	return root;
}

void Settings::setJson(const std::string &name, const Json::Value &value)
{
	if (!value.empty())
		set(name, fastWriteJson(value)); //todo: remove later

	MutexAutoLock lock(m_mutex);
	m_json[name] = value;
}

bool Settings::toJson(Json::Value &json) const
{
	MutexAutoLock lock(m_mutex);

	json = m_json;

	for (const auto &ir : m_settings)
		if (json[ir.first].empty()) {
			if (ir.second.is_group && ir.second.group) {
				Json::Value v;
				ir.second.group->toJson(v);
				if (!v.empty())
					json[ir.first] = v;
			} else {
				json[ir.first] = ir.second.value;
			}
		}

	for (const auto &key : m_json.getMemberNames())
		if (!m_json[key].empty())
			json[key] = m_json[key];

	return true;
}

bool Settings::fromJson(const Json::Value &json)
{
	if (!json.isObject())
		return false;
	m_json = json;
	for (const auto &key : json.getMemberNames()) {
		if (json[key].isObject()) {
			//setJson(key, json[key]); // save type info
			Settings s;
			s.fromJson(json[key]);
			setGroup(key, s);
		} else if (json[key].isArray()) {
			//setJson(key, json[key]);
		} else {
			set(key, json[key].asString());
			m_json.removeMember(key); // todo: remove. json comments drops here
		}
	}
	return true;
}

bool Settings::writeJsonFile(const std::string &filename)
{
	Json::Value json;
	toJson(json);

	std::ostringstream os(std::ios_base::binary);
	os << json;

	if (!fs::safeWriteToFile(filename.c_str(), os.str())) {
		errorstream << "Error writing json configuration file: \"" << filename << "\""
					<< std::endl;
		return false;
	}
	return true;
}

bool Settings::readJsonFile(const std::string &filename)
{
	std::ifstream is(filename.c_str(), std::ios_base::binary);
	if (!is.good())
		return false;
	Json::Value json;
	try {
		is >> json;
	} catch (const std::exception &e) {
		errorstream << "Error reading json file: \"" << filename << "\" : " << e.what()
					<< std::endl;
		return false;
	}
	return fromJson(json);
}

void Settings::msgpack_pack(msgpack::packer<msgpack::sbuffer> &pk) const
{
	Json::Value json;
	toJson(json);
	std::ostringstream os(std::ios_base::binary);
	os << json;
	pk.pack(os.str());
}

void Settings::msgpack_unpack(msgpack::object o)
{
	std::string data;
	o.convert(data);
	std::istringstream os(data, std::ios_base::binary);
	os >> m_json;
	fromJson(m_json);
}

bool Settings::setEntry(const std::string &name, const SettingsPtr &data, bool set_group)
{
	if (!checkNameValid(name))
		return false;

	{
		MutexAutoLock lock(m_mutex);

		SettingsEntry &entry = m_settings[name];

		entry.value = "";
		entry.group = data;
		entry.is_group = true;
		entry.group->m_end_tag = "}";
	}

	return true;
}

bool Settings::setEntry(const std::string &name, const std::string &data, bool set_group)
{
	if (!checkNameValid(name))
		return false;
	if (!checkValueValid(data))
		return false;

	{
		MutexAutoLock lock(m_mutex);

		SettingsEntry &entry = m_settings[name];

		entry.value = data;
		entry.group = nullptr;
		entry.is_group = false;
	}

	return true;
}
