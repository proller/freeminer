// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_store_common.h"

int ModApiFmMob::l_native_village_store_load(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	const std::string id(id_text, id_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	std::string error;
	if (!store.load(id, value, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	if (!valueToLua(L, value, 0)) {
		lua_settop(L, 0);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid or unsupported village record");
		return 2;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_save(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_value::Value value;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 1, value, 0, nodes)) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.save(value));
	return 1;
}

int ModApiFmMob::l_native_village_store_exists(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.exists(std::string(id_text, id_length)));
	return 1;
}

int ModApiFmMob::l_native_village_store_job_field(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t field_length = 0;
	const char *field = lua_tolstring(L, 3, &field_length);
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	if (!store.jobField(std::string(id_text, id_length),
				static_cast<std::int64_t>(job_number),
				std::string_view(field, field_length), value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_record_route_failure(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t previous = 0, current = 0;
	if (!store.recordRouteFailure(std::string(id_text, id_length),
				static_cast<std::int64_t>(job_number), previous, current)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, current);
	return 1;
}

int ModApiFmMob::l_native_village_store_record_pickup_failure(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t guid_length = 0;
	const char *guid = lua_tolstring(L, 3, &guid_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t previous = 0, current = 0;
	if (!store.recordPickupFailure(std::string(id_text, id_length),
				static_cast<std::int64_t>(job_number),
				std::string_view(guid, guid_length), previous, current)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, current);
	return 1;
}

int ModApiFmMob::l_native_village_store_harvest_drop_owned(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t guid_length = 0;
	const char *guid = lua_tolstring(L, 3, &guid_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.harvestDropOwned(std::string(id_text, id_length),
							   static_cast<std::int64_t>(job_number),
							   std::string_view(guid, guid_length)));
	return 1;
}

int ModApiFmMob::l_native_village_store_resident_carry(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t resident_length = 0;
	const char *resident = lua_tolstring(L, 2, &resident_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	if (!store.residentCarry(std::string(id_text, id_length),
				std::string_view(resident, resident_length), value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_field(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t field_length = 0;
	const char *field = lua_tolstring(L, 2, &field_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	if (!store.field(std::string(id_text, id_length),
				std::string_view(field, field_length), value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_set_job_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushboolean(L, false);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_value::Value fields;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 3, fields, 0, nodes)) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.setJobFields(std::string(id_text, id_length),
							   static_cast<std::int64_t>(job_number), fields));
	return 1;
}

int ModApiFmMob::l_native_village_store_job_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<std::string> fields;
	const lua_Integer count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 3)), 32);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 3, index);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			fields.emplace_back(text, length);
		}
		lua_pop(L, 1);
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	if (!store.jobFields(std::string(id_text, id_length),
				static_cast<std::int64_t>(job_number), fields, value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_set_resident_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t resident_length = 0;
	const char *resident = lua_tolstring(L, 2, &resident_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_value::Value fields;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 3, fields, 0, nodes)) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.setResidentFields(std::string(id_text, id_length),
							   std::string_view(resident, resident_length), fields));
	return 1;
}

int ModApiFmMob::l_native_village_store_clear_job_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) || !lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::vector<std::string> fields;
	const lua_Integer count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 3)), 32);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 3, index);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			fields.emplace_back(text, length);
		}
		lua_pop(L, 1);
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.clearJobFields(std::string(id_text, id_length),
							   static_cast<std::int64_t>(job_number), fields));
	return 1;
}

int ModApiFmMob::l_native_village_store_remove_job(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushboolean(L, false);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.removeJob(std::string(id_text, id_length),
							   static_cast<std::int64_t>(job_number)));
	return 1;
}

int ModApiFmMob::l_native_village_store_job(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!std::isfinite(job_number) || std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	if (!store.job(std::string(id_text, id_length), static_cast<std::int64_t>(job_number),
				value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_stock_pending_slots(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING ||
			(!lua_isnil(L, 2) && lua_type(L, 2) != LUA_TSTRING) ||
			(!lua_isnil(L, 3) && !lua_isnumber(L, 3))) {
		lua_newtable(L);
		lua_newtable(L);
		lua_newtable(L);
		return 3;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_newtable(L);
		lua_newtable(L);
		lua_newtable(L);
		return 3;
	}
	std::string except_resident;
	if (lua_type(L, 2) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, 2, &length);
		except_resident.assign(text, length);
	}
	std::optional<std::int64_t> except_job;
	if (lua_isnumber(L, 3)) {
		const lua_Number value = lua_tonumber(L, 3);
		if (!std::isfinite(value) || std::floor(value) != value ||
				value < static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::min()) ||
				value > static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::max())) {
			lua_newtable(L);
			lua_newtable(L);
			lua_newtable(L);
			return 3;
		}
		except_job = static_cast<std::int64_t>(value);
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_newtable(L);
		lua_newtable(L);
		lua_newtable(L);
		return 3;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value locked, sapling, hard;
	if (!store.stockPendingSlots(std::string(id_text, id_length), except_resident,
				except_job, locked, sapling, hard) ||
			!valueToLua(L, locked, 0) || !valueToLua(L, sapling, 0) ||
			!valueToLua(L, hard, 0)) {
		lua_settop(L, 0);
		lua_newtable(L);
		lua_newtable(L);
		lua_newtable(L);
	}
	return 3;
}

int ModApiFmMob::l_native_village_store_append_job(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_value::Value job;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, job, 0, nodes)) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t assigned = 0;
	if (!store.appendJob(std::string(id_text, id_length), job, assigned)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, assigned);
	return 1;
}

int ModApiFmMob::l_native_village_store_append_job_unique(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid job append");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	std::size_t field_length = 0;
	const char *field = lua_tolstring(L, 3, &field_length);
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value job, unique;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, job, 0, nodes) || !valueFromLua(L, 4, unique, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid job append");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t assigned = 0;
	std::string error;
	if (!store.appendJobUnique(std::string(id_text, id_length), job,
				std::string_view(field, field_length), unique, assigned, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushinteger(L, assigned);
	return 1;
}
