// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_value.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

#include "util/msgpack_serialize.h"

namespace fm_value
{
namespace
{
constexpr int MAX_DEPTH = 64;
constexpr std::size_t MAX_NODES = 200000;

bool encodeValue(msgpack::packer<msgpack::sbuffer> &packer, const Value &value)
{
	switch (value.type()) {
	case Value::Type::Null:
		packer.pack_nil();
		return true;
	case Value::Type::Bool:
		if (value.asBool())
			packer.pack_true();
		else
			packer.pack_false();
		return true;
	case Value::Type::Int:
		packer.pack_int64(value.asInt());
		return true;
	case Value::Type::Double:
		packer.pack_double(value.asDouble());
		return true;
	case Value::Type::String: {
		const std::string &text = value.asString();
		if (text.size() > std::numeric_limits<std::uint32_t>::max())
			return false;
		packer.pack_str(static_cast<std::uint32_t>(text.size()));
		packer.pack_str_body(text.data(), static_cast<std::uint32_t>(text.size()));
		return true;
	}
	case Value::Type::Array:
		if (value.children().size() > std::numeric_limits<std::uint32_t>::max())
			return false;
		packer.pack_array(static_cast<std::uint32_t>(value.children().size()));
		for (const Value &child : value.children()) {
			if (!encodeValue(packer, child))
				return false;
		}
		return true;
	case Value::Type::Object:
		if (value.children().size() > std::numeric_limits<std::uint32_t>::max())
			return false;
		packer.pack_map(static_cast<std::uint32_t>(value.children().size()));
		for (const Value &entry : value.children()) {
			if (!entry.isArray() || entry.children().size() != 2 ||
					!entry.children()[0].isKey())
				return false;
			if (!encodeValue(packer, entry.children()[0]))
				return false;
			if (!encodeValue(packer, entry.children()[1]))
				return false;
		}
		return true;
	}
	return false;
}

bool decodeValue(const msgpack::object &object, Value &out, int depth, std::size_t &nodes)
{
	if (depth > MAX_DEPTH || ++nodes > MAX_NODES)
		return false;
	switch (object.type) {
	case msgpack::type::NIL:
		out = Value::null();
		return true;
	case msgpack::type::BOOLEAN:
		out = Value::boolean(object.via.boolean);
		return true;
	case msgpack::type::POSITIVE_INTEGER:
		if (object.via.u64 <=
				static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
			out = Value::integer(static_cast<std::int64_t>(object.via.u64));
		else
			out = Value::real(static_cast<double>(object.via.u64));
		return true;
	case msgpack::type::NEGATIVE_INTEGER:
		out = Value::integer(object.via.i64);
		return true;
	case msgpack::type::FLOAT32:
	case msgpack::type::FLOAT64:
		out = Value::real(object.via.f64);
		return true;
	case msgpack::type::STR:
		out = Value::text(std::string(object.via.str.ptr, object.via.str.size));
		return true;
	case msgpack::type::BIN:
		out = Value::text(std::string(object.via.bin.ptr, object.via.bin.size));
		return true;
	case msgpack::type::ARRAY: {
		std::vector<Value> children;
		children.reserve(object.via.array.size);
		for (std::uint32_t i = 0; i < object.via.array.size; ++i) {
			Value child;
			if (!decodeValue(object.via.array.ptr[i], child, depth + 1, nodes))
				return false;
			children.push_back(std::move(child));
		}
		out = Value::array(std::move(children));
		return true;
	}
	case msgpack::type::MAP: {
		std::vector<Value> entries;
		entries.reserve(object.via.map.size);
		for (std::uint32_t i = 0; i < object.via.map.size; ++i) {
			Value key, value;
			if (!decodeValue(object.via.map.ptr[i].key, key, depth + 1, nodes) ||
					!key.isKey() ||
					!decodeValue(object.via.map.ptr[i].val, value, depth + 1, nodes))
				return false;
			entries.push_back(Value::array({std::move(key), std::move(value)}));
		}
		out = Value::object(std::move(entries));
		return true;
	}
	default:
		return false;
	}
}
} // namespace

Value Value::null()
{
	return Value();
}

Value Value::boolean(bool value)
{
	Value result;
	result.m_type = Type::Bool;
	result.m_bool = value;
	return result;
}

Value Value::integer(std::int64_t value)
{
	Value result;
	result.m_type = Type::Int;
	result.m_int = value;
	return result;
}

Value Value::real(double value)
{
	Value result;
	result.m_type = Type::Double;
	result.m_double = value;
	return result;
}

Value Value::text(std::string value)
{
	Value result;
	result.m_type = Type::String;
	result.m_string = std::move(value);
	return result;
}

Value Value::array(std::vector<Value> children)
{
	Value result;
	result.m_type = Type::Array;
	result.m_children = std::move(children);
	return result;
}

Value Value::object(std::vector<Value> entries)
{
	Value result;
	result.m_type = Type::Object;
	result.m_children = std::move(entries);
	return result;
}

bool Value::asBool(bool fallback) const
{
	return m_type == Type::Bool ? m_bool : fallback;
}

std::int64_t Value::asInt(std::int64_t fallback) const
{
	if (m_type == Type::Int)
		return m_int;
	if (m_type == Type::Double && std::isfinite(m_double))
		return static_cast<std::int64_t>(m_double);
	return fallback;
}

double Value::asDouble(double fallback) const
{
	if (m_type == Type::Double)
		return m_double;
	if (m_type == Type::Int)
		return static_cast<double>(m_int);
	return fallback;
}

const std::string &Value::asString() const
{
	static const std::string empty;
	return m_type == Type::String ? m_string : empty;
}

bool Value::isKey() const
{
	return m_type == Type::String || m_type == Type::Int || m_type == Type::Bool;
}

bool Value::equals(const Value &other) const
{
	if (m_type != other.m_type)
		return false;
	switch (m_type) {
	case Type::Null:
		return true;
	case Type::Bool:
		return m_bool == other.m_bool;
	case Type::Int:
		return m_int == other.m_int;
	case Type::Double:
		return m_double == other.m_double;
	case Type::String:
		return m_string == other.m_string;
	case Type::Array:
	case Type::Object:
		if (m_children.size() != other.m_children.size())
			return false;
		for (std::size_t i = 0; i < m_children.size(); ++i) {
			if (!m_children[i].equals(other.m_children[i]))
				return false;
		}
		return true;
	}
	return false;
}

bool Value::getMember(const Value &key, Value &out) const
{
	const Value *member = getMemberPtr(key);
	if (!member)
		return false;
	out = *member;
	return true;
}

const Value *Value::getMemberPtr(const Value &key) const
{
	if (m_type != Type::Object)
		return nullptr;
	for (const Value &entry : m_children) {
		if (entry.m_type == Type::Array && entry.m_children.size() == 2 &&
				entry.m_children[0].equals(key))
			return &entry.m_children[1];
	}
	return nullptr;
}

Value *Value::getMemberPtr(const Value &key)
{
	if (m_type != Type::Object)
		return nullptr;
	for (Value &entry : m_children) {
		if (entry.m_type == Type::Array && entry.m_children.size() == 2 &&
				entry.m_children[0].equals(key))
			return &entry.m_children[1];
	}
	return nullptr;
}

bool Value::setMember(const Value &key, Value value)
{
	if (m_type != Type::Object || !key.isKey())
		return false;
	for (Value &entry : m_children) {
		if (entry.m_type == Type::Array && entry.m_children.size() == 2 &&
				entry.m_children[0].equals(key)) {
			entry.m_children[1] = std::move(value);
			return true;
		}
	}
	m_children.push_back(Value::array({key, std::move(value)}));
	return true;
}

bool Value::removeMember(const Value &key)
{
	if (m_type != Type::Object)
		return false;
	for (std::size_t i = 0; i < m_children.size(); ++i) {
		Value &entry = m_children[i];
		if (entry.m_type == Type::Array && entry.m_children.size() == 2 &&
				entry.m_children[0].equals(key)) {
			m_children.erase(m_children.begin() + static_cast<std::ptrdiff_t>(i));
			return true;
		}
	}
	return false;
}

bool encode(const Value &value, std::string &out)
{
	msgpack::sbuffer buffer;
	msgpack::packer<msgpack::sbuffer> packer(&buffer);
	if (!encodeValue(packer, value))
		return false;
	out.assign(buffer.data(), buffer.size());
	return true;
}

bool decode(std::string_view data, Value &out)
{
	try {
		msgpack::unpacker unpacker;
		unpacker.reserve_buffer(data.size());
		std::memcpy(unpacker.buffer(), data.data(), data.size());
		unpacker.buffer_consumed(data.size());
		msgpack::object_handle handle;
		if (!unpacker.next(handle) || unpacker.nonparsed_size() != 0)
			return false;
		std::size_t nodes = 0;
		return decodeValue(handle.get(), out, 0, nodes);
	} catch (...) {
		return false;
	}
}
} // namespace fm_value
