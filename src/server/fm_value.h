// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fm_value
{

// Generic recursive value used for native village/job records. Objects are
// stored as arrays of two-element [key, value] arrays so recursive containers
// use only std::vector and remain valid with incomplete element types.
class Value
{
public:
	enum class Type : std::uint8_t
	{
		Null,
		Bool,
		Int,
		Double,
		String,
		Array,
		Object,
	};

	Value() = default;

	static Value null();
	static Value boolean(bool value);
	static Value integer(std::int64_t value);
	static Value real(double value);
	static Value text(std::string value);
	static Value array(std::vector<Value> children);
	static Value object(std::vector<Value> entries);

	Type type() const { return m_type; }
	bool isNull() const { return m_type == Type::Null; }
	bool isObject() const { return m_type == Type::Object; }
	bool isArray() const { return m_type == Type::Array; }
	bool isString() const { return m_type == Type::String; }

	bool asBool(bool fallback = false) const;
	std::int64_t asInt(std::int64_t fallback = 0) const;
	double asDouble(double fallback = 0.0) const;
	const std::string &asString() const;

	const std::vector<Value> &children() const { return m_children; }
	std::vector<Value> &children() { return m_children; }

	bool isKey() const;
	bool equals(const Value &other) const;
	bool getMember(const Value &key, Value &out) const;
	const Value *getMemberPtr(const Value &key) const;
	Value *getMemberPtr(const Value &key);
	bool setMember(const Value &key, Value value);
	bool removeMember(const Value &key);

private:
	Type m_type = Type::Null;
	bool m_bool = false;
	std::int64_t m_int = 0;
	double m_double = 0.0;
	std::string m_string;
	std::vector<Value> m_children;
};

bool encode(const Value &value, std::string &out);
bool decode(std::string_view data, Value &out);

} // namespace fm_value
