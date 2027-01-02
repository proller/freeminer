// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning_common.h"

#include "server/fm_village_identity.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace
{
constexpr std::size_t MAX_CANONICAL_SIZE = 131072;
constexpr unsigned MAX_TABLE_DEPTH = 16;

struct TemplateKey
{
	int type;
	std::string string_value;
	lua_Number number_value = 0;
};

void push_key(lua_State *L, const TemplateKey &key)
{
	if (key.type == LUA_TSTRING)
		lua_pushlstring(L, key.string_value.data(), key.string_value.size());
	else
		lua_pushnumber(L, key.number_value);
}

bool append_bounded(std::string &output, std::string_view value)
{
	if (value.size() > MAX_CANONICAL_SIZE - output.size())
		return false;
	output.append(value.data(), value.size());
	return true;
}

bool encode_value(lua_State *L, int index, unsigned depth,
		std::unordered_set<const void *> &active, std::string &output, std::string &error)
{
	index = absolute_index(L, index);
	const int type = lua_type(L, index);
	switch (type) {
	case LUA_TNIL:
		return append_bounded(output, "nil");
	case LUA_TBOOLEAN:
		return append_bounded(output, lua_toboolean(L, index) ? "b1" : "b0");
	case LUA_TNUMBER: {
		const lua_Number number = lua_tonumber(L, index);
		if (!std::isfinite(number)) {
			error = "non-finite template value";
			return false;
		}
		char buffer[64];
		const int length = std::snprintf(buffer, sizeof(buffer), "n%.17g", number);
		if (length < 0 || static_cast<std::size_t>(length) >= sizeof(buffer))
			return false;
		for (int i = 0; i < length; ++i) {
			if (buffer[i] == ',')
				buffer[i] = '.';
		}
		return append_bounded(output, std::string_view(buffer, length));
	}
	case LUA_TSTRING: {
		std::size_t length = 0;
		const char *value = lua_tolstring(L, index, &length);
		const std::string prefix = "s" + std::to_string(length) + ":";
		return append_bounded(output, prefix) &&
			   append_bounded(output, std::string_view(value, length));
	}
	case LUA_TTABLE:
		break;
	default:
		error = "unsupported template value type ";
		error += lua_typename(L, type);
		return false;
	}

	if (depth > MAX_TABLE_DEPTH) {
		error = "cyclic or excessively nested template";
		return false;
	}
	const void *identity = lua_topointer(L, index);
	if (!active.insert(identity).second) {
		error = "cyclic or excessively nested template";
		return false;
	}

	std::vector<TemplateKey> keys;
	lua_pushnil(L);
	while (lua_next(L, index) != 0) {
		const int key_type = lua_type(L, -2);
		if (key_type != LUA_TSTRING && key_type != LUA_TNUMBER) {
			lua_pop(L, 2);
			active.erase(identity);
			error = "unsupported template key";
			return false;
		}
		TemplateKey key;
		key.type = key_type;
		if (key_type == LUA_TSTRING) {
			std::size_t length = 0;
			const char *value = lua_tolstring(L, -2, &length);
			key.string_value.assign(value, length);
		} else {
			key.number_value = lua_tonumber(L, -2);
		}
		keys.push_back(std::move(key));
		lua_pop(L, 1);
	}
	std::sort(keys.begin(), keys.end(),
			[](const TemplateKey &left, const TemplateKey &right) {
				if (left.type != right.type)
					return left.type == LUA_TNUMBER;
				if (left.type == LUA_TNUMBER)
					return left.number_value < right.number_value;
				return left.string_value < right.string_value;
			});

	const std::string table_prefix = "t" + std::to_string(keys.size()) + "{";
	if (!append_bounded(output, table_prefix)) {
		active.erase(identity);
		return false;
	}
	for (const TemplateKey &key : keys) {
		push_key(L, key);
		lua_pushvalue(L, -1);
		lua_gettable(L, index);
		std::string encoded_key;
		std::string encoded_value;
		const bool key_ok = encode_value(L, -2, depth + 1, active, encoded_key, error);
		const bool value_ok =
				key_ok && encode_value(L, -1, depth + 1, active, encoded_value, error);
		lua_pop(L, 2);
		if (!key_ok || !value_ok) {
			active.erase(identity);
			return false;
		}
		const std::string key_size = std::to_string(encoded_key.size()) + ":";
		const std::string value_size = std::to_string(encoded_value.size()) + ":";
		if (!append_bounded(output, key_size) || !append_bounded(output, encoded_key) ||
				!append_bounded(output, value_size) ||
				!append_bounded(output, encoded_value)) {
			active.erase(identity);
			return false;
		}
	}
	active.erase(identity);
	return append_bounded(output, "}");
}

int invalid_identity(lua_State *L, const std::string &message)
{
	lua_pushnil(L);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_concrete_template_identity(lua_State *L)
{
	if (lua_gettop(L) != 2 || lua_type(L, 1) != LUA_TSTRING ||
			lua_type(L, 2) != LUA_TTABLE)
		return invalid_identity(L, "expected base_id string and template table");

	std::string canonical;
	std::string error;
	std::unordered_set<const void *> active;
	if (!encode_value(L, 2, 0, active, canonical, error)) {
		if (error.empty())
			error = "concrete template serialization exceeds the native limit";
		return invalid_identity(L, error);
	}
	std::size_t base_size = 0;
	const char *base_data = lua_tolstring(L, 1, &base_size);
	const auto digest = fm_village_identity::template_identity(
			std::string_view(base_data, base_size), canonical);
	if (!digest)
		return invalid_identity(L,
				"base_id must be 1 to 64 ASCII bytes and canonical must be 1 to "
				"131072 bytes");

	const std::string base(base_data, base_size);
	const std::string id =
			base.substr(0, std::min<std::size_t>(base.size(), 39)) + "_" + *digest;
	lua_pushlstring(L, id.data(), id.size());
	return 1;
}
