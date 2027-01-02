// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_rules_common.h"

int ModApiFmMob::l_native_guest_bed_validate_index_entry(lua_State *L)
{
	luaL_checkstack(L, 20, "native guest bed index validation stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !safe_position_table(L, 3) ||
			lua_type(L, 4) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 4))) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 1, "id");
	const bool valid_id =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	const int entry_id = lua_gettop(L);
	lua_getfield(L, 1, "player");
	const bool valid_player = lua_type(L, -1) == LUA_TSTRING;
	const int entry_player = lua_gettop(L);
	lua_getfield(L, 1, "bed");
	const bool valid_bed_id = lua_type(L, -1) == LUA_TSTRING;
	const int bed_id = lua_gettop(L);
	lua_getfield(L, 1, "position");
	const int entry_position = lua_gettop(L);
	const bool valid_position = safe_position_table(L, entry_position) &&
								inside_radius(L, entry_position, 3, 0.01);
	if (!valid_id || !valid_player || !valid_bed_id || !valid_position) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "beds");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int beds = lua_gettop(L);
	lua_pushvalue(L, bed_id);
	lua_gettable(L, beds);
	const int bed = lua_gettop(L);
	if (!lua_istable(L, bed)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, bed, "pos");
	const bool bed_matches = inside_radius(L, -1, 3, 0.01);
	lua_pop(L, 1);
	if (!bed_matches) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, 2, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int reservations = lua_gettop(L);
	lua_pushvalue(L, bed_id);
	lua_gettable(L, reservations);
	const int reservation = lua_gettop(L);
	const bool valid = guest_reservation_active(L, reservation, lua_tonumber(L, 4));
	if (!valid) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, reservation, "id");
	const bool id_matches = lua_equal(L, -1, entry_id) != 0;
	lua_pop(L, 1);
	lua_getfield(L, reservation, "player");
	const bool player_matches = lua_equal(L, -1, entry_player) != 0;
	lua_pop(L, 1);
	lua_pushboolean(L, id_matches && player_matches);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_position_from_node(lua_State *L)
{
	luaL_checkstack(L, 12, "native guest bed node position stack");
	if (!safe_position_table(L, 1)) {
		lua_pushnil(L);
		lua_pushliteral(L, "unavailable");
		return 2;
	}
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		lua_pushliteral(L, "unavailable");
		return 2;
	}
	const v3pos_t node_position = read_v3pos(L, 1);
	const MapNode node = env->getMap().getNodeTry(node_position);
	if (node.getContent() == CONTENT_IGNORE) {
		lua_pushnil(L);
		lua_pushliteral(L, "unavailable");
		return 2;
	}
	const ContentFeatures &features = env->getGameDef()->ndef()->get(node);
	const int bed_part = features.getGroup("bed");
	v3pos_t bed_position = node_position;
	if (bed_part == 2) {
		lua_getglobal(L, "core");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "unavailable");
			return 2;
		}
		lua_getfield(L, -1, "facedir_to_dir");
		lua_remove(L, -2);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "unavailable");
			return 2;
		}
		lua_pushinteger(L, node.param2);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "unavailable");
			return 2;
		}
		double direction[3] = {};
		if (!point_values(L, -1, direction)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			lua_pushliteral(L, "unavailable");
			return 2;
		}
		lua_pop(L, 1);
		bed_position -= v3pos_t(direction[0], direction[1], direction[2]);
	} else if (bed_part != 1) {
		lua_pushnil(L);
		lua_pushliteral(L, "not_bed");
		return 2;
	}
	if (bed_position.X < -32767 || bed_position.X > 32766 || bed_position.Y < -32767 ||
			bed_position.Y > 32766 || bed_position.Z < -32767 || bed_position.Z > 32766) {
		lua_pushnil(L);
		lua_pushliteral(L, "unavailable");
		return 2;
	}
	push_v3pos(L, bed_position);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_index_write(lua_State *L)
{
	std::string key;
	if (!guest_bed_index_key(L, 4, key) || lua_type(L, 1) != LUA_TSTRING ||
			lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int argument_count = lua_gettop(L);
	l_native_guest_bed_index_encode(L);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, lua_gettop(L) - argument_count);
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t value_length = 0;
	const char *value = lua_tolstring(L, -1, &value_length);
	ModStorageDatabase *database = guest_bed_storage_database(L);
	const bool written = database && database->setModEntry(GUEST_BED_STORAGE_MOD, key,
											 std::string_view(value, value_length));
	std::string readback;
	const bool verified = written &&
						  database->getModEntry(GUEST_BED_STORAGE_MOD, key, &readback) &&
						  readback == std::string(value, value_length);
	lua_pop(L, lua_gettop(L) - argument_count);
	lua_pushboolean(L, verified);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_index_clear(lua_State *L)
{
	std::string key;
	if (lua_type(L, 1) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *value = lua_tolstring(L, 1, &length);
		key.assign(value, length);
	} else if (!guest_bed_index_key(L, 1, key)) {
		lua_pushboolean(L, false);
		return 1;
	}
	ModStorageDatabase *database = guest_bed_storage_database(L);
	lua_pushboolean(L, database && database->setModEntry(GUEST_BED_STORAGE_MOD, key, ""));
	return 1;
}

int ModApiFmMob::l_native_guest_bed_reservation_at(lua_State *L)
{
	luaL_checkstack(L, 24, "native guest bed reservation lookup stack");
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	std::string key;
	if (!guest_bed_index_key(L, 1, key)) {
		lua_pushnil(L);
		return 1;
	}
	if (!lua_isfunction(L, 3))
		return fail("booking_index_unavailable");
	if (lua_type(L, 2) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, 2)))
		return fail("game_time_unavailable");
	ModStorageDatabase *database = guest_bed_storage_database(L);
	if (!database)
		return fail("booking_index_unavailable");
	std::string raw;
	if (!database->getModEntry(GUEST_BED_STORAGE_MOD, key, &raw)) {
		lua_pushnil(L);
		return 1;
	}
	if (raw.empty()) {
		lua_pushnil(L);
		return 1;
	}

	auto clear_stale_key = [&]() {
		lua_pushvalue(L, 3);
		lua_pushlstring(L, key.data(), key.size());
		if (lua_pcall(L, 1, 0, 0) != 0)
			lua_pop(L, 1);
	};
	auto push_core_function = [L](const char *name) {
		lua_getglobal(L, "core");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		lua_getfield(L, -1, name);
		lua_remove(L, -2);
		if (lua_isfunction(L, -1))
			return true;
		lua_pop(L, 1);
		return false;
	};

	if (!push_core_function("native_guest_bed_index_decode")) {
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, raw.data(), raw.size());
	if (lua_pcall(L, 1, 1, 0) != 0) {
		lua_pop(L, 1);
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}
	const int entry = lua_gettop(L);
	if (!lua_istable(L, entry)) {
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, entry, "village");
	const bool village_id_valid = lua_type(L, -1) == LUA_TSTRING;
	lua_getfield(L, entry, "bed");
	const bool bed_id_valid = lua_type(L, -1) == LUA_TSTRING;
	lua_pop(L, 2);
	if (!village_id_valid || !bed_id_valid) {
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}

	// Load only the fields needed to validate the decoded index entry.
	lua_getfield(L, entry, "village");
	const int village_id = lua_gettop(L);
	static constexpr const char *VILLAGE_FIELDS[] = {"beds", "guest_bed_reservations"};
	if (!push_guest_village_view(L, village_id, VILLAGE_FIELDS, 2)) {
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}
	const int village = lua_gettop(L);
	if (lua_isnil(L, village)) {
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}
	if (!lua_istable(L, village))
		return fail("village_record_unavailable");
	if (!push_core_function("native_guest_bed_validate_index_entry"))
		return fail("village_record_unavailable");
	lua_pushvalue(L, entry);
	lua_pushvalue(L, village);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 4, 1, 0) != 0) {
		lua_pop(L, 1);
		return fail("village_record_unavailable");
	}
	const bool valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!valid) {
		clear_stale_key();
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, entry, "bed");
	const int bed_id = lua_gettop(L);
	lua_getfield(L, village, "guest_bed_reservations");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, bed_id);
	lua_gettable(L, -2);
	if (lua_istable(L, -1)) {
		const int reservation = lua_gettop(L);
		push_guest_reservation_copy(L, reservation);
		lua_replace(L, reservation);
	}
	return 1;
}

int ModApiFmMob::l_native_guest_bed_book(lua_State *L)
{
	return guest_bed_booking_orchestrate(L, false);
}

int ModApiFmMob::l_native_guest_bed_renew(lua_State *L)
{
	return guest_bed_booking_orchestrate(L, true);
}

int ModApiFmMob::l_native_guest_bed_install_rightclick(lua_State *L)
{
	lua_getglobal(L, "beds");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const int beds = lua_gettop(L);
	lua_getfield(L, beds, "_freeminer_guest_booking_wrapper");
	if (lua_toboolean(L, -1)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pop(L, 1);
	lua_getfield(L, beds, "on_rightclick");
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushcclosure(L, guest_bed_rightclick, 1);
	lua_setfield(L, beds, "on_rightclick");
	lua_pushboolean(L, true);
	lua_setfield(L, beds, "_freeminer_guest_booking_wrapper");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_guest_bed_index_encode(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3) || !safe_position_table(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 3, "id");
	const bool valid_id =
			lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
	const double id = valid_id ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	lua_getfield(L, 3, "player");
	const bool valid_player = lua_type(L, -1) == LUA_TSTRING;
	const char *player = valid_player ? lua_tostring(L, -1) : nullptr;
	const std::string player_name = player ? player : "";
	lua_pop(L, 1);
	if (!valid_id || !valid_player) {
		lua_pushnil(L);
		return 1;
	}
	double position[3] = {};
	if (!point_values(L, 4, position)) {
		lua_pushnil(L);
		return 1;
	}
	auto field = [](std::string key, fm_value::Value value) {
		return fm_value::Value::array(
				{fm_value::Value::text(std::move(key)), std::move(value)});
	};
	fm_value::Value record = fm_value::Value::object(
			{field("village", fm_value::Value::text(lua_tostring(L, 1))),
					field("bed", fm_value::Value::text(lua_tostring(L, 2))),
					field("id", fm_value::Value::real(id)),
					field("player", fm_value::Value::text(player_name)),
					field("position",
							fm_value::Value::object({field("x", fm_value::Value::real(
																		position[0])),
									field("y", fm_value::Value::real(position[1])),
									field("z", fm_value::Value::real(position[2]))}))});
	std::string encoded;
	if (!fm_value::encode(record, encoded)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushlstring(L, encoded.data(), encoded.size());
	return 1;
}

int ModApiFmMob::l_native_guest_bed_index_decode(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t length = 0;
	const char *data = lua_tolstring(L, 1, &length);
	fm_value::Value record;
	if (!fm_value::decode(std::string_view(data, length), record) || !record.isObject()) {
		lua_pushnil(L);
		return 1;
	}
	auto text_member = [&record](const char *name) -> const std::string * {
		const fm_value::Value *value = record.getMemberPtr(fm_value::Value::text(name));
		return value && value->type() == fm_value::Value::Type::String
					   ? &value->asString()
					   : nullptr;
	};
	auto number_member = [&record](const char *name, double &out) {
		const fm_value::Value *value = record.getMemberPtr(fm_value::Value::text(name));
		if (!value || (value->type() != fm_value::Value::Type::Double &&
							  value->type() != fm_value::Value::Type::Int))
			return false;
		out = value->asDouble();
		return std::isfinite(out);
	};
	const std::string *village = text_member("village");
	const std::string *bed = text_member("bed");
	const std::string *player = text_member("player");
	double id = 0.0;
	const fm_value::Value *position =
			record.getMemberPtr(fm_value::Value::text("position"));
	if (!village || !bed || !player || !number_member("id", id) || !position ||
			!position->isObject()) {
		lua_pushnil(L);
		return 1;
	}
	auto position_value = [position](const char *axis, double &out) {
		const fm_value::Value *value =
				position->getMemberPtr(fm_value::Value::text(axis));
		if (!value || (value->type() != fm_value::Value::Type::Double &&
							  value->type() != fm_value::Value::Type::Int))
			return false;
		out = value->asDouble();
		return std::isfinite(out);
	};
	double point[3] = {};
	if (!position_value("x", point[0]) || !position_value("y", point[1]) ||
			!position_value("z", point[2])) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 5);
	lua_pushlstring(L, village->data(), village->size());
	lua_setfield(L, -2, "village");
	lua_pushlstring(L, bed->data(), bed->size());
	lua_setfield(L, -2, "bed");
	lua_pushnumber(L, id);
	lua_setfield(L, -2, "id");
	lua_pushlstring(L, player->data(), player->size());
	lua_setfield(L, -2, "player");
	lua_createtable(L, 0, 3);
	const char *axes[] = {"x", "y", "z"};
	for (int axis = 0; axis < 3; ++axis) {
		lua_pushnumber(L, point[axis]);
		lua_setfield(L, -2, axes[axis]);
	}
	lua_setfield(L, -2, "position");
	return 1;
}
