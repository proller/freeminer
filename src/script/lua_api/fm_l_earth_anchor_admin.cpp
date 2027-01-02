// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_anchor_persistence_common.h"

int ModApiFmMob::l_native_earth_anchor_admin_start_rebuild(lua_State *L)
{
	luaL_checkstack(L, 24, "admin Earth anchor rebuild queue stack");
	const char *player = luaL_checkstring(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	const lua_Integer chunksize = luaL_checkinteger(L, 3);
	const lua_Integer horizontal = luaL_checkinteger(L, 4);
	const lua_Integer vertical = luaL_checkinteger(L, 5);
	const lua_Integer maximum = luaL_checkinteger(L, 6);
	const char *identity = luaL_checkstring(L, 7);
	luaL_checkany(L, 8);
	const int base = lua_gettop(L);
	auto fail = [&](const char *message) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	if (chunksize < 1 || chunksize > 64 || horizontal < 0 || horizontal > 7 ||
			vertical < 0 || vertical > 1 || maximum < 1 || maximum > 256)
		return fail("Invalid Earth anchor rebuild bounds");
	const lua_Integer side = horizontal * 2 + 1;
	const lua_Integer count = side * side * (vertical * 2 + 1);
	if (count > maximum)
		return fail("Earth anchor district rebuild exceeds the configured chunk limit");
	const lua_Integer span = chunksize * 16;
	std::array<double, 3> player_position{};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 2, i == 0 ? "x" : i == 1 ? "y" : "z");
		player_position[static_cast<std::size_t>(i)] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(player_position[static_cast<std::size_t>(i)]) ||
				std::abs(player_position[static_cast<std::size_t>(i)]) >
						static_cast<double>(std::numeric_limits<pos_t>::max()))
			return fail("Player position is outside the supported range");
	}
	std::array<std::int64_t, 3> center_values{};
	const double mapgen_offset = -std::floor(static_cast<double>(chunksize) / 2.0);
	for (std::size_t i = 0; i < center_values.size(); ++i) {
		const double block = std::floor(player_position[i] / 16.0);
		const double chunk_axis =
				(std::floor((block - mapgen_offset) / chunksize) * chunksize +
						mapgen_offset) *
				16.0;
		center_values[i] = static_cast<std::int64_t>(chunk_axis);
		if (center_values[i] < std::numeric_limits<pos_t>::min() ||
				center_values[i] > std::numeric_limits<pos_t>::max())
			return fail("Mapgen chunk is outside the supported position range");
	}
	const v3pos_t center(static_cast<pos_t>(center_values[0]),
			static_cast<pos_t>(center_values[1]), static_cast<pos_t>(center_values[2]));

	struct Chunk
	{
		v3pos_t position;
		std::int64_t distance;
	};
	std::vector<Chunk> chunks;
	chunks.reserve(static_cast<std::size_t>(count));
	for (lua_Integer dy = -vertical; dy <= vertical; ++dy) {
		for (lua_Integer dx = -horizontal; dx <= horizontal; ++dx) {
			for (lua_Integer dz = -horizontal; dz <= horizontal; ++dz) {
				const std::int64_t x = static_cast<std::int64_t>(center.X) + dx * span;
				const std::int64_t y = static_cast<std::int64_t>(center.Y) + dy * span;
				const std::int64_t z = static_cast<std::int64_t>(center.Z) + dz * span;
				if (x < std::numeric_limits<pos_t>::min() ||
						x > std::numeric_limits<pos_t>::max() ||
						y < std::numeric_limits<pos_t>::min() ||
						y > std::numeric_limits<pos_t>::max() ||
						z < std::numeric_limits<pos_t>::min() ||
						z > std::numeric_limits<pos_t>::max())
					return fail(
							"Earth anchor district exceeds the supported position range");
				chunks.push_back({v3pos_t(static_cast<pos_t>(x), static_cast<pos_t>(y),
										  static_cast<pos_t>(z)),
						dx * dx + dy * dy + dz * dz});
			}
		}
	}
	std::sort(chunks.begin(), chunks.end(), [](const Chunk &a, const Chunk &b) {
		return std::tie(a.distance, a.position.Y, a.position.X, a.position.Z) <
			   std::tie(b.distance, b.position.Y, b.position.X, b.position.Z);
	});

	lua_createtable(L, static_cast<int>(chunks.size()), 0);
	const int queue = lua_gettop(L);
	for (std::size_t i = 0; i < chunks.size(); ++i) {
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, static_cast<lua_Number>(chunks[i].position.X));
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, static_cast<lua_Number>(chunks[i].position.Y));
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, static_cast<lua_Number>(chunks[i].position.Z));
		lua_setfield(L, -2, "z");
		lua_rawseti(L, queue, static_cast<int>(i + 1));
	}
	lua_createtable(L, 0, 8);
	const int batch = lua_gettop(L);
	lua_pushstring(L, player);
	lua_setfield(L, batch, "player");
	lua_pushvalue(L, queue);
	lua_setfield(L, batch, "queue");
	lua_pushinteger(L, static_cast<lua_Integer>(chunks.size()));
	lua_setfield(L, batch, "total");
	lua_pushinteger(L, 1);
	lua_setfield(L, batch, "next_index");
	for (const char *field : {"completed", "failed", "anchors"}) {
		lua_pushinteger(L, 0);
		lua_setfield(L, batch, field);
	}
	lua_getglobal(L, "os");
	lua_getfield(L, -1, "time");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("System clock is unavailable");
	lua_call(L, 0, 1);
	lua_setfield(L, batch, "next_attempt");

	lua_createtable(L, 0, 8);
	const int saved = lua_gettop(L);
	lua_pushinteger(L, 1);
	lua_setfield(L, saved, "version");
	lua_pushstring(L, identity);
	lua_setfield(L, saved, "identity");
	lua_pushstring(L, player);
	lua_setfield(L, saved, "player");
	lua_pushvalue(L, queue);
	lua_setfield(L, saved, "queue");
	for (const char *field : {"next_index", "completed", "failed", "anchors"}) {
		lua_getfield(L, batch, field);
		lua_setfield(L, saved, field);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		return fail("Could not serialize Earth anchor rebuild state");
	lua_pushvalue(L, saved);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING)
		return fail("Could not serialize Earth anchor rebuild state");
	const int serialized = lua_gettop(L);
	lua_getfield(L, 8, "set_string");
	if (!lua_isfunction(L, -1))
		return fail("Could not persist Earth anchor rebuild state");
	lua_pushvalue(L, 8);
	lua_pushliteral(L, "anchor_rebuild:state");
	lua_pushvalue(L, serialized);
	if (lua_pcall(L, 3, 1, 0) != 0 || (lua_isboolean(L, -1) && !lua_toboolean(L, -1)))
		return fail("Could not persist Earth anchor rebuild state");
	lua_settop(L, batch);
	lua_pushboolean(L, true);
	lua_pushvalue(L, batch);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_admin_validate_rebuild(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Integer maximum = luaL_checkinteger(L, 3);
	const int saved = 1;
	auto reject = [&]() {
		lua_pushboolean(L, false);
		return 1;
	};
	lua_getfield(L, saved, "version");
	const bool valid_version =
			lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1.0;
	lua_pop(L, 1);
	if (!valid_version)
		return reject();
	lua_getfield(L, saved, "identity");
	const bool valid_identity =
			lua_type(L, -1) == LUA_TSTRING && lua_rawequal(L, -1, 2) != 0;
	lua_pop(L, 1);
	lua_getfield(L, saved, "player");
	size_t player_length = 0;
	const bool player_is_string = lua_type(L, -1) == LUA_TSTRING;
	const char *player = lua_tolstring(L, -1, &player_length);
	const bool valid_player = player_is_string && player && player_length <= 20;
	lua_pop(L, 1);
	lua_getfield(L, saved, "queue");
	if (!valid_identity || !valid_player || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		return reject();
	}
	const int queue = lua_gettop(L);
	const lua_Integer total = static_cast<lua_Integer>(lua_objlen(L, queue));
	if (maximum < 0 || total > maximum) {
		lua_pop(L, 1);
		return reject();
	}
	auto counter = [&](const char *field, double &value) {
		lua_getfield(L, saved, field);
		const bool numeric = lua_type(L, -1) == LUA_TNUMBER;
		value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return numeric && std::isfinite(value) && std::floor(value) == value;
	};
	double next_index = 0.0, completed = 0.0, failed = 0.0, anchors = 0.0;
	if (!counter("next_index", next_index) || next_index < 1.0 ||
			next_index > static_cast<double>(total + 1) ||
			!counter("completed", completed) || completed < 0.0 ||
			completed > static_cast<double>(total) || !counter("failed", failed) ||
			failed < 0.0 || failed > static_cast<double>(total) ||
			!counter("anchors", anchors) || anchors < 0.0 ||
			anchors > static_cast<double>(total) * 256.0 ||
			completed + failed != next_index - 1.0) {
		lua_pop(L, 1);
		return reject();
	}
	for (lua_Integer i = 1; i <= total; ++i) {
		lua_rawgeti(L, queue, static_cast<int>(i));
		const int position = lua_gettop(L);
		if (!lua_istable(L, position)) {
			lua_pop(L, 2);
			return reject();
		}
		for (const char *axis : {"x", "y", "z"}) {
			lua_getfield(L, position, axis);
			const double value = lua_tonumber(L, -1);
			const bool valid = lua_type(L, -1) == LUA_TNUMBER && std::isfinite(value) &&
							   std::floor(value) == value &&
							   std::abs(value) <= 2147483647.0;
			lua_pop(L, 1);
			if (!valid) {
				lua_pop(L, 2);
				return reject();
			}
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_admin_restore_rebuild(lua_State *L)
{
	luaL_checkstack(L, 24, "admin Earth anchor rebuild restore stack");
	luaL_checkany(L, 1); // Mod storage userdata.
	luaL_checktype(L, 2, LUA_TSTRING);
	const lua_Integer maximum = luaL_checkinteger(L, 3);
	const int storage = 1;
	auto result = [&](const char *status, int batch) {
		lua_pushstring(L, status);
		if (batch)
			lua_pushvalue(L, batch);
		else
			lua_pushnil(L);
		return 2;
	};
	lua_getfield(L, storage, "get_string");
	if (!lua_isfunction(L, -1))
		return result("read_error", 0);
	lua_pushvalue(L, storage);
	lua_pushliteral(L, "anchor_rebuild:state");
	if (lua_pcall(L, 2, 1, 0) != 0)
		return result("read_error", 0);
	if (lua_type(L, -1) != LUA_TSTRING)
		return result("empty", 0);
	const char *raw = lua_tostring(L, -1);
	if (!raw || raw[0] == '\0')
		return result("empty", 0);
	const int raw_index = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "deserialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1))
		goto invalid_state;
	lua_pushvalue(L, raw_index);
	lua_pushboolean(L, true);
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_istable(L, -1))
		goto invalid_state;
	{
		const int saved = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_anchor_admin_validate_rebuild);
		lua_pushvalue(L, saved);
		lua_pushvalue(L, 2);
		lua_pushinteger(L, maximum);
		lua_call(L, 3, 1);
		const bool valid = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!valid)
			goto invalid_state;
		lua_createtable(L, 0, 8);
		const int batch = lua_gettop(L);
		for (const char *field :
				{"player", "queue", "next_index", "completed", "failed", "anchors"}) {
			lua_getfield(L, saved, field);
			lua_setfield(L, batch, field);
		}
		lua_getfield(L, saved, "queue");
		const lua_Integer total = static_cast<lua_Integer>(lua_objlen(L, -1));
		lua_pop(L, 1);
		lua_pushinteger(L, total);
		lua_setfield(L, batch, "total");
		lua_getglobal(L, "os");
		lua_getfield(L, -1, "time");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1))
			lua_call(L, 0, 1);
		else {
			lua_pop(L, 1);
			lua_pushnumber(L, 0.0);
		}
		lua_pushnumber(L, lua_tonumber(L, -1) + 1.0);
		lua_replace(L, -2);
		lua_setfield(L, batch, "next_attempt");
		return result("restored", batch);
	}

invalid_state: {
	lua_getfield(L, storage, "set_string");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, storage);
		lua_pushliteral(L, "anchor_rebuild:state");
		lua_pushliteral(L, "");
		if (lua_pcall(L, 3, 0, 0) != 0)
			lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	return result("invalid", 0);
}
}

int ModApiFmMob::l_native_earth_anchor_admin_save_rebuild(lua_State *L)
{
	luaL_checkstack(L, 20, "admin Earth anchor state persistence stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	luaL_checkany(L, 3);
	const int batch = 1;
	const int identity = 2;
	const int storage = 3;
	lua_createtable(L, 0, 8);
	const int saved = lua_gettop(L);
	lua_pushinteger(L, 1);
	lua_setfield(L, saved, "version");
	lua_pushvalue(L, identity);
	lua_setfield(L, saved, "identity");
	for (const char *field :
			{"player", "queue", "next_index", "completed", "failed", "anchors"}) {
		lua_getfield(L, batch, field);
		lua_setfield(L, saved, field);
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "serialize");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, saved);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int serialized = lua_gettop(L);
	lua_getfield(L, storage, "set_string");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, storage);
	lua_pushliteral(L, "anchor_rebuild:state");
	lua_pushvalue(L, serialized);
	const bool saved_ok = lua_pcall(L, 3, 1, 0) == 0 &&
						  !(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
	lua_pushboolean(L, saved_ok);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_admin_accept_rebuild_result(lua_State *L)
{
	luaL_checkstack(L, 24, "admin Earth anchor result acceptance stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const bool valid_chunksize =
			lua_type(L, 3) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, 3)) &&
			lua_tonumber(L, 3) >= 1.0 && lua_tonumber(L, 3) <= 64.0 &&
			std::floor(lua_tonumber(L, 3)) == lua_tonumber(L, 3);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	auto reject = [&](int detail, const char *fallback) {
		lua_pushboolean(L, false);
		if (detail)
			lua_pushvalue(L, detail);
		else
			lua_pushstring(L, fallback);
		lua_pushboolean(L, false);
		return 3;
	};
	lua_getfield(L, 1, "error");
	if (lua_toboolean(L, -1))
		return reject(lua_gettop(L), nullptr);
	lua_pop(L, 1);
	if (!valid_chunksize)
		return reject(0, "rebuild result does not match the requested mapgen chunk");
	lua_getfield(L, 1, "minp");
	const int minp = lua_gettop(L);
	lua_getfield(L, 1, "maxp");
	const int maxp = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_anchor_valid_bounds);
	lua_pushvalue(L, minp);
	lua_pushvalue(L, maxp);
	lua_call(L, 2, 1);
	const bool bounds_valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!bounds_valid)
		return reject(0, "invalid result bounds");
	lua_pushcfunction(L, l_native_earth_anchor_chunk_min);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_call(L, 2, 1);
	const int expected_minp = lua_gettop(L);
	const double span = lua_tonumber(L, 3) * 16.0;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, minp, axis);
		const double actual_min = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, expected_minp, axis);
		const double expected_min = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, maxp, axis);
		const double actual_max = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (actual_min != expected_min || actual_max != actual_min + span - 1.0)
			return reject(0, "rebuild result does not match the requested mapgen chunk");
	}
	lua_createtable(L, 0, 2);
	const int batch = lua_gettop(L);
	lua_pushinteger(L, 1);
	lua_setfield(L, batch, "version");
	lua_getfield(L, 1, "anchors");
	lua_setfield(L, batch, "anchors");
	lua_pushvalue(L, 4);
	lua_pushvalue(L, minp);
	lua_pushvalue(L, maxp);
	lua_pushvalue(L, batch);
	lua_call(L, 3, 2);
	const int accepted = lua_gettop(L) - 1;
	const int detail = lua_gettop(L);
	const bool success = lua_toboolean(L, accepted) != 0;
	bool retry_storage = false;
	if (!success && lua_type(L, detail) == LUA_TSTRING) {
		retry_storage = std::string_view(lua_tostring(L, detail)) ==
						"anchor storage write failed";
	}
	lua_pushvalue(L, accepted);
	lua_pushvalue(L, detail);
	lua_pushboolean(L, retry_storage);
	return 3;
}

int ModApiFmMob::l_native_earth_anchor_admin_poll_rebuild(lua_State *L)
{
	luaL_checkstack(L, 32, "admin Earth anchor rebuild poll stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const double now = luaL_checknumber(L, 2);
	const double timeout = luaL_checknumber(L, 3);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 6, LUA_TFUNCTION);
	const int batch = 1;
	auto set_number = [&](const char *field, double value) {
		lua_pushnumber(L, value);
		lua_setfield(L, batch, field);
	};
	auto add_number = [&](const char *field, double amount) {
		lua_getfield(L, batch, field);
		const double value = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		set_number(field, value + amount);
	};
	auto clear_active = [&]() {
		lua_pushnil(L);
		lua_setfield(L, batch, "active");
	};
	lua_getfield(L, batch, "active");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "idle");
		lua_pushnil(L);
		return 2;
	}
	const int active = lua_gettop(L);
	lua_getfield(L, active, "started");
	const double started = lua_tonumber(L, -1);
	const bool expired = lua_type(L, -1) == LUA_TNUMBER && now - started > timeout;
	lua_pop(L, 1);
	if (expired) {
		if (lua_isfunction(L, 5)) {
			lua_getfield(L, active, "id");
			lua_pushvalue(L, 5);
			lua_insert(L, -2);
			if (lua_pcall(L, 1, 0, 0) != 0)
				lua_pop(L, 1);
		}
		add_number("failed", 1.0);
		add_number("next_index", 1.0);
		clear_active();
		lua_pushboolean(L, true);
		lua_setfield(L, batch, "persist_dirty");
		set_number("next_attempt", now + 2.0);
		lua_pushliteral(L, "timeout");
		lua_pushnil(L);
		return 2;
	}
	lua_getfield(L, active, "id");
	lua_pushvalue(L, 4);
	lua_insert(L, -2);
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pushliteral(L, "poll_error");
		lua_insert(L, -2);
		return 2;
	}
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "pending");
		lua_pushnil(L);
		return 2;
	}
	const int result = lua_gettop(L);
	lua_getfield(L, batch, "queue");
	const int queue = lua_gettop(L);
	lua_getfield(L, batch, "next_index");
	const int next_index = static_cast<int>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	lua_rawgeti(L, queue, next_index);
	const int requested_position = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_anchor_admin_accept_rebuild_result);
	lua_pushvalue(L, result);
	lua_pushvalue(L, requested_position);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 6);
	lua_call(L, 4, 3);
	const int success = lua_gettop(L) - 2;
	const int detail = lua_gettop(L) - 1;
	const bool retry_storage = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	const bool accepted = lua_toboolean(L, success) != 0;
	if (retry_storage) {
		clear_active();
		set_number("next_attempt", now + 2.0);
		lua_pushliteral(L, "storage_retry");
		lua_pushvalue(L, detail);
		return 2;
	}
	if (accepted) {
		add_number("completed", 1.0);
		add_number("anchors", lua_tonumber(L, detail));
	} else {
		add_number("failed", 1.0);
	}
	add_number("next_index", 1.0);
	clear_active();
	lua_pushboolean(L, true);
	lua_setfield(L, batch, "persist_dirty");
	set_number("next_attempt", now + 2.0);
	lua_pushstring(L, accepted ? "completed" : "failed");
	lua_pushvalue(L, detail);
	return 2;
}

int ModApiFmMob::l_native_earth_anchor_admin_advance_rebuild(lua_State *L)
{
	luaL_checkstack(L, 20, "admin Earth anchor rebuild advance stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	const double now = luaL_checknumber(L, 2);
	luaL_checkany(L, 4); // Mod storage userdata.
	const int batch = 1;
	const int storage = 4;
	auto result = [&](const char *status, int detail, bool cleared) {
		lua_pushstring(L, status);
		if (detail)
			lua_pushvalue(L, detail);
		else
			lua_pushnil(L);
		lua_pushboolean(L, cleared);
		return 3;
	};
	auto clear_persisted_batch = [&]() {
		const int base = lua_gettop(L);
		lua_getfield(L, storage, "set_string");
		if (!lua_isfunction(L, -1)) {
			lua_settop(L, base);
			return false;
		}
		lua_pushvalue(L, storage);
		lua_pushliteral(L, "anchor_rebuild:state");
		lua_pushliteral(L, "");
		const bool ok = lua_pcall(L, 3, 1, 0) == 0 &&
						!(lua_isboolean(L, -1) && !lua_toboolean(L, -1));
		lua_settop(L, base);
		return ok;
	};
	lua_getfield(L, batch, "finished_reported");
	const bool finished_reported = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (finished_reported) {
		const bool cleared = clear_persisted_batch();
		return result(cleared ? "cleared" : "finished_wait", 0, cleared);
	}

	lua_getfield(L, batch, "active");
	const bool has_active = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, batch, "queue");
	const int queue = lua_gettop(L);
	const lua_Integer total =
			lua_istable(L, queue) ? static_cast<lua_Integer>(lua_objlen(L, queue)) : 0;
	lua_getfield(L, batch, "next_index");
	const lua_Integer next_index = static_cast<lua_Integer>(lua_tointeger(L, -1));
	lua_pop(L, 1);
	if (!has_active && next_index >= 1 && next_index <= total) {
		lua_getfield(L, batch, "next_attempt");
		const double next_attempt = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (now >= next_attempt) {
			if (!lua_isfunction(L, 3)) {
				lua_pushnumber(L, now + 2.0);
				lua_setfield(L, batch, "next_attempt");
				lua_pushliteral(L, "request API is unavailable");
				const int error = lua_gettop(L);
				return result("request_error", error, false);
			}
			lua_rawgeti(L, queue, static_cast<int>(next_index));
			const int position = lua_gettop(L);
			lua_pushvalue(L, 3);
			lua_pushvalue(L, position);
			if (lua_pcall(L, 1, 1, 0) != 0) {
				const int error = lua_gettop(L);
				lua_pushnumber(L, now + 2.0);
				lua_setfield(L, batch, "next_attempt");
				return result("request_error", error, false);
			}
			if (lua_type(L, -1) == LUA_TNUMBER) {
				const int id = lua_gettop(L);
				lua_createtable(L, 0, 3);
				const int active = lua_gettop(L);
				lua_pushvalue(L, id);
				lua_setfield(L, active, "id");
				lua_pushnumber(L, now);
				lua_setfield(L, active, "started");
				lua_pushinteger(L, next_index);
				lua_setfield(L, active, "index");
				lua_setfield(L, batch, "active");
				return result("requested", 0, false);
			}
			lua_pushnumber(L, now + 2.0);
			lua_setfield(L, batch, "next_attempt");
			return result("request_retry", 0, false);
		}
		return result("waiting", 0, false);
	}
	if (has_active || next_index <= total)
		return result("active", 0, false);
	lua_pushboolean(L, true);
	lua_setfield(L, batch, "finished_reported");
	const bool cleared = clear_persisted_batch();
	return result("finished", 0, cleared);
}

int ModApiFmMob::l_native_earth_anchor_admin_poll_current(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Admin rebuild state.
	luaL_checkany(L, 2);			  // Mod storage.
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checkinteger(L, 4);
	luaL_checktype(L, 5, LUA_TFUNCTION); // Accept result callback.
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	const int core = lua_gettop(L);
	lua_getfield(L, core, "poll_earth_mob_anchor_rebuild");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 2);
		return 0;
	}
	const int poll = lua_gettop(L);
	lua_getfield(L, core, "cancel_earth_mob_anchor_rebuild");
	const int cancel = lua_gettop(L);
	lua_getfield(L, core, "request_earth_mob_anchor_rebuild");
	const int request = lua_gettop(L);
	double chunksize = 0;
	lua_getfield(L, core, "get_mapgen_setting");
	if (lua_isfunction(L, -1)) {
		lua_pushliteral(L, "chunksize");
		lua_call(L, 1, 1);
		chunksize = lua_tonumber(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	if (!std::isfinite(chunksize) || std::floor(chunksize) != chunksize)
		chunksize = 0;
	double now = 0;
	lua_getglobal(L, "os");
	lua_getfield(L, -1, "time");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_call(L, 0, 1);
		now = lua_tonumber(L, -1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_pushcfunction(L, l_native_earth_anchor_admin_step);
	for (int index : {1, 2, 3, 4})
		lua_pushvalue(L, index);
	lua_pushnumber(L, chunksize);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, poll);
	lua_pushvalue(L, cancel);
	lua_pushvalue(L, request);
	lua_pushnumber(L, now);
	lua_call(L, 10, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_admin_runtime_step(lua_State *L)
{
	lua_settop(L, 0);
	lua_pushcfunction(L, l_native_earth_anchor_admin_poll_current);
	for (int index = 1; index <= 5; ++index)
		lua_pushvalue(L, lua_upvalueindex(index));
	lua_call(L, 5, 0);
	lua_pushcfunction(L, l_native_earth_anchor_background_step_current);
	lua_pushvalue(L, lua_upvalueindex(6)); // Background rebuild state.
	lua_pushvalue(L, lua_upvalueindex(2)); // Storage.
	lua_pushvalue(L, lua_upvalueindex(3)); // Cache identity.
	lua_pushvalue(L, lua_upvalueindex(5)); // Accept callback.
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	for (const char *name : {"poll_earth_mob_anchor_rebuild",
				 "cancel_earth_mob_anchor_rebuild", "request_earth_mob_anchor_rebuild"})
		lua_getfield(L, core, name);
	lua_remove(L, core);
	lua_pushvalue(L, lua_upvalueindex(7));	// Admin rebuild check.
	lua_pushvalue(L, lua_upvalueindex(8));	// Cached chunk query.
	lua_pushvalue(L, lua_upvalueindex(9));	// State persistence callback.
	lua_pushvalue(L, lua_upvalueindex(10)); // State clear callback.
	lua_call(L, 11, 0);
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_admin_register_runtime_step(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE); // Admin rebuild state.
	luaL_checkany(L, 2);			  // Mod storage.
	luaL_checktype(L, 3, LUA_TSTRING);
	luaL_checkinteger(L, 4);
	luaL_checktype(L, 5, LUA_TFUNCTION);  // Accept result callback.
	luaL_checktype(L, 6, LUA_TTABLE);	  // Background rebuild state.
	luaL_checktype(L, 7, LUA_TFUNCTION);  // Admin rebuild check.
	luaL_checktype(L, 8, LUA_TFUNCTION);  // Cached chunk query.
	luaL_checktype(L, 9, LUA_TFUNCTION);  // State persistence callback.
	luaL_checktype(L, 10, LUA_TFUNCTION); // State clear callback.
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 5);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, 10);
	lua_pushcclosure(L, l_native_earth_anchor_admin_runtime_step, 10);
	const int callback = lua_gettop(L);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "register_globalstep");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushvalue(L, callback);
	lua_call(L, 1, 0);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_admin_step(lua_State *L)
{
	luaL_checkstack(L, 40, "admin Earth anchor rebuild step stack");
	luaL_checktype(L, 1, LUA_TTABLE); // Admin rebuild state.
	luaL_checkany(L, 2);			  // Mod storage.
	luaL_checktype(L, 3, LUA_TSTRING);
	const lua_Integer maximum = luaL_checkinteger(L, 4);
	luaL_checktype(L, 6, LUA_TFUNCTION); // Accept result callback.
	luaL_checktype(L, 7, LUA_TFUNCTION); // Poll callback.
	luaL_checkany(L, 8);				 // Optional cancel callback.
	luaL_checkany(L, 9);				 // Optional request callback.
	const double now = luaL_checknumber(L, 10);
	const int state = 1;
	const int storage = 2;
	const int identity = 3;
	const int chunksize = 5;
	auto log = [&](const char *level, const std::string &message) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		lua_pushstring(L, level);
		lua_pushlstring(L, message.data(), message.size());
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	};
	auto report = [&](int batch, const std::string &message) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "chat_send_player");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		lua_getfield(L, batch, "player");
		lua_pushlstring(L, message.data(), message.size());
		if (lua_pcall(L, 2, 0, 0) != 0)
			lua_pop(L, 1);
	};
	auto detail_string = [&](int index) {
		const char *value =
				lua_type(L, index) == LUA_TSTRING ? lua_tostring(L, index) : nullptr;
		return value ? std::string(value) : std::string("unknown error");
	};
	lua_getfield(L, state, "restore_checked");
	const bool restore_checked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!restore_checked) {
		lua_pushboolean(L, true);
		lua_setfield(L, state, "restore_checked");
		lua_pushcfunction(L, l_native_earth_anchor_admin_restore_rebuild);
		lua_pushvalue(L, storage);
		lua_pushvalue(L, identity);
		lua_pushinteger(L, maximum);
		lua_call(L, 3, 2);
		const int restore_status = lua_gettop(L) - 1;
		const int restored = lua_gettop(L);
		const char *status = lua_tostring(L, restore_status);
		if (status && std::string_view(status) == "restored" &&
				lua_istable(L, restored)) {
			lua_pushvalue(L, state);
			lua_pushvalue(L, restored);
			lua_setfield(L, -2, "batch");
			lua_pop(L, 1);
			lua_getfield(L, restored, "next_index");
			const lua_Integer next_index = lua_tointeger(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, restored, "queue");
			const lua_Integer total = lua_objlen(L, -1);
			lua_pop(L, 1);
			std::ostringstream message;
			message << "[freeminer_earth_mobs] resuming saved anchor rebuild at chunk "
					<< std::min<lua_Integer>(next_index, total + 1) << "/" << total;
			log("action", message.str());
		} else if (status && std::string_view(status) == "invalid") {
			log("warning", "[freeminer_earth_mobs] discarding invalid saved anchor "
						   "rebuild state");
		} else if (status && std::string_view(status) == "read_error") {
			log("warning", "[freeminer_earth_mobs] cannot read saved anchor rebuild "
						   "state; automatic resume is disabled for this session");
		}
		lua_settop(L, 10);
	}
	lua_getfield(L, state, "batch");
	if (!lua_istable(L, -1))
		return 0;
	const int batch = lua_gettop(L);
	auto save_if_dirty = [&]() {
		lua_getfield(L, batch, "persist_dirty");
		const bool dirty = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!dirty)
			return true;
		lua_pushcfunction(L, l_native_earth_anchor_admin_save_rebuild);
		lua_pushvalue(L, batch);
		lua_pushvalue(L, identity);
		lua_pushvalue(L, storage);
		lua_call(L, 3, 1);
		const bool saved = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!saved) {
			lua_pushnumber(L, now + 2.0);
			lua_setfield(L, batch, "next_attempt");
			return false;
		}
		lua_pushnil(L);
		lua_setfield(L, batch, "persist_dirty");
		return true;
	};
	if (!save_if_dirty())
		return 0;
	lua_pushcfunction(L, l_native_earth_anchor_admin_poll_rebuild);
	lua_pushvalue(L, batch);
	lua_pushnumber(L, now);
	lua_pushnumber(L, 300.0);
	lua_pushvalue(L, 7);
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 6);
	lua_pushvalue(L, chunksize);
	lua_call(L, 7, 2);
	const int poll_status = lua_gettop(L) - 1;
	const int poll_detail = lua_gettop(L);
	const char *poll_value = lua_tostring(L, poll_status);
	const std::string poll_name = poll_value ? poll_value : "";
	if (poll_name == "timeout") {
		report(batch, "Earth anchor rebuild chunk timed out; continuing district batch");
	} else if (poll_name == "poll_error") {
		log("warning", "[freeminer_earth_mobs] anchor rebuild poll failed: " +
							   detail_string(poll_detail));
	} else if (poll_name == "storage_retry") {
		log("warning", "[freeminer_earth_mobs] anchor storage write failed; retrying "
					   "the same rebuild chunk");
	} else if (poll_name == "failed") {
		log("warning", "[freeminer_earth_mobs] anchor rebuild failed: " +
							   detail_string(poll_detail));
	}
	if (poll_name == "completed" || poll_name == "failed") {
		lua_getfield(L, batch, "completed");
		const lua_Integer completed = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "failed");
		const lua_Integer failed = lua_tointeger(L, -1);
		lua_pop(L, 1);
		if ((completed + failed) % 8 == 0) {
			lua_getfield(L, batch, "total");
			const lua_Integer total = lua_tointeger(L, -1);
			lua_pop(L, 1);
			std::ostringstream message;
			message << "Earth anchor district rebuild: " << completed + failed << "/"
					<< total << " chunks, " << failed << " failed";
			report(batch, message.str());
		}
	}
	lua_settop(L, batch);
	if (!save_if_dirty())
		return 0;
	lua_pushcfunction(L, l_native_earth_anchor_admin_advance_rebuild);
	lua_pushvalue(L, batch);
	lua_pushnumber(L, now);
	lua_pushvalue(L, 9);
	lua_pushvalue(L, storage);
	lua_call(L, 4, 3);
	const int advance_status = lua_gettop(L) - 2;
	const int advance_detail = lua_gettop(L) - 1;
	const bool cleared = lua_toboolean(L, -1) != 0;
	const char *advance_value = lua_tostring(L, advance_status);
	const std::string advance_name = advance_value ? advance_value : "";
	if (advance_name == "request_error") {
		log("warning", "[freeminer_earth_mobs] anchor rebuild request failed: " +
							   detail_string(advance_detail));
	} else if (advance_name == "finished") {
		lua_getfield(L, batch, "completed");
		const lua_Integer completed = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "total");
		const lua_Integer total = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "anchors");
		const lua_Integer anchors = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "failed");
		const lua_Integer failed = lua_tointeger(L, -1);
		lua_pop(L, 1);
		std::ostringstream message;
		message << "Earth anchor district rebuild finished: " << completed << "/" << total
				<< " chunks, " << anchors << " anchors, " << failed
				<< " failed (world nodes unchanged)";
		report(batch, message.str());
	}
	if (cleared) {
		lua_pushnil(L);
		lua_setfield(L, state, "batch");
	}
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_admin_register_commands(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int context = 1;
	auto register_command = [&](const char *name, const char *description, int mode,
									const char *params) {
		lua_createtable(L, 0, 4);
		const int definition = lua_gettop(L);
		lua_pushstring(L, description);
		lua_setfield(L, definition, "description");
		if (params) {
			lua_pushstring(L, params);
			lua_setfield(L, definition, "params");
		}
		lua_newtable(L);
		lua_pushboolean(L, true);
		lua_setfield(L, -2, "server");
		lua_setfield(L, definition, "privs");
		lua_pushvalue(L, context);
		lua_pushinteger(L, mode);
		lua_pushcclosure(L, l_native_earth_anchor_admin_dispatch_command, 2);
		lua_setfield(L, definition, "func");
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_chatcommand");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1))
			return luaL_error(L, "chat command registration is unavailable");
		lua_pushstring(L, name);
		lua_pushvalue(L, definition);
		lua_call(L, 2, 0);
		return 0;
	};
	register_command("earth_mob_rebuild_anchors",
			"Rebuild Earth mob anchors for the mapgen chunk at your position", 1,
			nullptr);
	register_command("earth_mob_rebuild_district",
			"Rebuild Earth mob anchors in a bounded mapgen-chunk district", 2,
			"[horizontal_radius 0-7] [vertical_radius 0-1]");
	register_command("earth_mob_rebuild_status",
			"Show Earth mob anchor rebuild queue status", 3, nullptr);
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_admin_dispatch_command(lua_State *L)
{
	luaL_checkstack(L, 32, "Earth anchor admin command stack");
	const int context = lua_upvalueindex(1);
	const int mode = static_cast<int>(lua_tointeger(L, lua_upvalueindex(2)));
	auto result = [&](bool success, const std::string &message) {
		lua_pushboolean(L, success);
		lua_pushlstring(L, message.data(), message.size());
		return 2;
	};
	auto value_string = [&](int index) {
		const char *value = lua_tostring(L, index);
		return std::string(value ? value : "Earth anchor rebuild failed");
	};
	auto context_field = [&](const char *name) {
		lua_getfield(L, context, name);
		return lua_gettop(L);
	};
	auto now_value = [&]() {
		lua_getglobal(L, "os");
		lua_getfield(L, -1, "time");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return 0.0;
		}
		lua_call(L, 0, 1);
		const double now = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return now;
	};
	if (mode == 3) {
		const int state = context_field("background_state");
		lua_getfield(L, state, "background_rebuild_restore_checked");
		const bool restore_checked = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!restore_checked)
			return result(true, "Earth anchor background rebuild state is loading");
		lua_getfield(L, state, "background_rebuild_restore_failed");
		const bool restore_failed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (restore_failed)
			return result(true,
					"Earth anchor background rebuild state could not be read; automatic resume is disabled");
		const double now = now_value();
		lua_getfield(L, state, "background_rebuild_retry_queue");
		const int retries = lua_gettop(L);
		int retry_ready = 0, retry_waiting = 0;
		double retry_next = 0.0;
		bool has_retry_next = false;
		for (int i = 1, count = lua_objlen(L, retries); i <= count; ++i) {
			lua_rawgeti(L, retries, i);
			lua_getfield(L, -1, "retry_after");
			const double retry_after = lua_tonumber(L, -1);
			lua_pop(L, 2);
			if (retry_after <= now) {
				++retry_ready;
			} else {
				++retry_waiting;
				if (!has_retry_next || retry_after < retry_next) {
					retry_next = retry_after;
					has_retry_next = true;
				}
			}
		}
		const double wait = has_retry_next ? std::max(0.0, retry_next - now) : 0.0;
		lua_getfield(L, state, "background_rebuild_batch");
		if (!lua_istable(L, -1)) {
			if (lua_objlen(L, retries) == 0)
				return result(true,
						"Earth anchor background rebuild idle; no deferred failed chunks");
			std::ostringstream message;
			message << "Earth anchor background rebuild idle; " << retry_ready
					<< " failed chunks ready, " << retry_waiting << " waiting (next in "
					<< static_cast<lua_Integer>(wait) << "s)";
			return result(true, message.str());
		}
		const int batch = lua_gettop(L);
		lua_getfield(L, batch, "queue");
		const lua_Integer queue_size = lua_objlen(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "next_index");
		const lua_Integer next_index = lua_tointeger(L, -1);
		lua_pop(L, 1);
		const lua_Integer remaining =
				std::max<lua_Integer>(0, queue_size - next_index + 1);
		lua_getfield(L, batch, "completed");
		const lua_Integer completed = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "failed");
		const lua_Integer failed = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, batch, "active");
		const bool active = lua_istable(L, -1);
		lua_pop(L, 1);
		std::ostringstream message;
		message << "Earth anchor background rebuild: " << completed + failed << "/"
				<< queue_size << " done, " << failed << " current-batch failures, "
				<< remaining << " chunks remaining, "
				<< (active ? "worker active" : "worker idle") << "; " << retry_ready
				<< " failed chunks ready and " << retry_waiting << " waiting (next in "
				<< static_cast<lua_Integer>(wait) << "s)";
		return result(true, message.str());
	}
	if (mode != 1 && mode != 2)
		return result(false, "Unknown Earth anchor command");
	if (lua_type(L, 1) != LUA_TSTRING)
		return result(false, "Player name is unavailable");
	const int player_name = 1;
	const int poll = context_field("poll");
	const int request = context_field("request");
	if (!lua_isfunction(L, poll) || !lua_isfunction(L, request))
		return result(false, "Read-only Earth anchor rebuild API is unavailable");
	const int state = context_field("state");
	lua_getfield(L, state, "restore_checked");
	const bool restore_checked = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!restore_checked) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "get_mapgen_setting");
		lua_remove(L, -2);
		lua_pushliteral(L, "chunksize");
		lua_call(L, 1, 1);
		const double chunksize = lua_tonumber(L, -1);
		const int chunksize_index = lua_gettop(L);
		const int storage = context_field("storage");
		const int identity = context_field("identity");
		const int maximum = context_field("maximum");
		const int accept = context_field("accept");
		lua_pushcfunction(L, l_native_earth_anchor_admin_step);
		lua_pushvalue(L, state);
		lua_pushvalue(L, storage);
		lua_pushvalue(L, identity);
		lua_pushvalue(L, maximum);
		lua_pushnumber(L, chunksize);
		lua_pushvalue(L, accept);
		lua_pushvalue(L, poll);
		lua_pushvalue(L, context_field("cancel"));
		lua_pushvalue(L, request);
		lua_pushnumber(L, now_value());
		lua_call(L, 10, 0);
		lua_settop(L, chunksize_index - 1);
	}
	lua_getfield(L, state, "batch");
	if (lua_istable(L, -1))
		return result(false, "An Earth anchor rebuild batch is already running");
	lua_pop(L, 1);
	std::string parameter;
	if (lua_type(L, 2) == LUA_TSTRING)
		parameter = lua_tostring(L, 2);
	lua_Integer horizontal = mode == 1 ? 0 : 1;
	lua_Integer vertical = 0;
	if (mode == 2) {
		std::istringstream input(parameter);
		std::string first, second, extra;
		input >> first >> second >> extra;
		auto parse_radius = [](const std::string &text, lua_Integer &value) {
			if (text.empty())
				return false;
			for (unsigned char ch : text) {
				if (ch < '0' || ch > '9')
					return false;
			}
			try {
				value = std::stoll(text);
			} catch (...) {
				return false;
			}
			return true;
		};
		if (!extra.empty() || (!first.empty() && !parse_radius(first, horizontal)) ||
				(!second.empty() && !parse_radius(second, vertical)) || horizontal > 7 ||
				vertical > 1)
			return result(false,
					"Usage: /earth_mob_rebuild_district [horizontal_radius 0-7] [vertical_radius 0-1]");
	}
	const int maximum = context_field("maximum");
	const lua_Integer maximum_chunks = luaL_checkinteger(L, maximum);
	const lua_Integer side = horizontal * 2 + 1;
	const lua_Integer requested_chunks = side * side * (vertical * 2 + 1);
	if (requested_chunks > maximum_chunks) {
		std::ostringstream message;
		message << "District rebuild is limited to " << maximum_chunks << " chunks";
		return result(false, message.str());
	}
	lua_getglobal(L, "core");
	const int core = lua_gettop(L);
	lua_getfield(L, core, "get_player_by_name");
	lua_pushvalue(L, player_name);
	lua_call(L, 1, 1);
	const int player = lua_gettop(L);
	if (!lua_istable(L, player) && !lua_isuserdata(L, player))
		return result(false, "Player position unavailable");
	lua_getfield(L, player, "get_pos");
	if (!lua_isfunction(L, -1))
		return result(false, "Player position unavailable");
	lua_pushvalue(L, player);
	lua_call(L, 1, 1);
	const int position = lua_gettop(L);
	if (!lua_istable(L, position))
		return result(false, "Player position unavailable");
	lua_getfield(L, core, "get_mapgen_setting");
	lua_pushliteral(L, "chunksize");
	lua_call(L, 1, 1);
	const double chunksize_value = lua_tonumber(L, -1);
	if (!std::isfinite(chunksize_value) ||
			std::floor(chunksize_value) != chunksize_value || chunksize_value < 1 ||
			chunksize_value > 64)
		return result(false, "Earth mapgen chunk size is unavailable or invalid");
	const int storage = context_field("storage");
	const int identity = context_field("identity");
	lua_pushcfunction(L, l_native_earth_anchor_admin_start_rebuild);
	lua_pushvalue(L, player_name);
	lua_pushvalue(L, position);
	lua_pushnumber(L, chunksize_value);
	lua_pushinteger(L, horizontal);
	lua_pushinteger(L, vertical);
	lua_pushinteger(L, maximum_chunks);
	lua_pushvalue(L, identity);
	lua_pushvalue(L, storage);
	lua_call(L, 8, 2);
	const bool started = lua_toboolean(L, -2) != 0;
	const int batch = lua_gettop(L);
	if (!started) {
		const std::string error = value_string(batch);
		return result(false, error);
	}
	lua_pushvalue(L, state);
	lua_pushvalue(L, batch);
	lua_setfield(L, -2, "batch");
	lua_getfield(L, batch, "queue");
	const lua_Integer count = lua_objlen(L, -1);
	std::ostringstream message;
	message << "Queued " << count << " Earth anchor chunks; nearest chunks run first";
	return result(true, message.str());
}
