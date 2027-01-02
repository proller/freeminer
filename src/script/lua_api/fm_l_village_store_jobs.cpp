// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_store_common.h"

int ModApiFmMob::l_native_village_store_update_gather_priorities(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid gather priority update");
		return 2;
	}
	std::size_t id_length = 0, area_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *area = lua_tolstring(L, 2, &area_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value priorities;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 3, priorities, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid gather priority update");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.updateGatherPriorities(std::string(id_text, id_length),
				std::string_view(area, area_length), priorities, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_set_stock_targets(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid targets");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value targets;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, targets, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid targets");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.setStockTargets(std::string(id_text, id_length), targets, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_create(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value meeting, stockpile;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, meeting, 0, nodes) ||
			!valueFromLua(L, 3, stockpile, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.create(std::string(id_text, id_length), meeting, stockpile, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_set_resource_areas(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid areas");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value areas;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, areas, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid areas");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.setResourceAreas(std::string(id_text, id_length), areas, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_remove_jobs_by_field(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 4) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid job removal");
		return 2;
	}
	std::size_t id_length = 0, field_length = 0, absent_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *field = lua_tolstring(L, 2, &field_length);
	const char *absent = lua_tolstring(L, 4, &absent_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value value;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 3, value, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid job removal");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value removed;
	std::string error;
	if (!store.removeJobsByField(std::string(id_text, id_length),
				std::string_view(field, field_length), value,
				std::string_view(absent, absent_length), removed, &error) ||
			!valueToLua(L, removed, 0)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_refresh_need_priorities(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid need priority update");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value urgency, leased, food_tools, meal_values;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, urgency, 0, nodes) || !valueFromLua(L, 3, leased, 0, nodes) ||
			!valueFromLua(L, 4, food_tools, 0, nodes) ||
			!valueFromLua(L, 5, meal_values, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid need priority update");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.refreshNeedPriorities(std::string(id_text, id_length), urgency, leased,
				food_tools, meal_values, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_resident(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0, resident_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *resident = lua_tolstring(L, 2, &resident_length);
	if (!fm_village::validId(id_text, id_length)) {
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
	if (!store.resident(std::string(id_text, id_length),
				std::string_view(resident, resident_length), value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_has_job_field(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0, kind_length = 0, field_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *kind = lua_tolstring(L, 2, &kind_length);
	const char *field = lua_tolstring(L, 3, &field_length);
	if (!fm_village::validId(id_text, id_length)) {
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
	if (!valueFromLua(L, 4, value, 0, nodes)) {
		lua_pushboolean(L, false);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.hasJobField(std::string(id_text, id_length),
							   std::string_view(kind, kind_length),
							   std::string_view(field, field_length), value));
	return 1;
}

int ModApiFmMob::l_native_village_store_append_job_dependent(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid dependent job");
		return 2;
	}
	std::size_t id_length = 0, resident_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *resident = lua_tolstring(L, 4, &resident_length);
	const lua_Number parent_number = lua_tonumber(L, 3);
	if (!fm_village::validId(id_text, id_length) || !std::isfinite(parent_number) ||
			std::floor(parent_number) != parent_number ||
			parent_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			parent_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid dependent job");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value job;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, job, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid dependent job");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t assigned = 0;
	std::string error;
	if (!store.appendJobDependent(std::string(id_text, id_length), job,
				static_cast<std::int64_t>(parent_number),
				std::string_view(resident, resident_length), assigned, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushinteger(L, assigned);
	return 1;
}

int ModApiFmMob::l_native_village_store_link_job_prerequisite(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) || !lua_isnumber(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const lua_Number parent_number = lua_tonumber(L, 2);
	const lua_Number child_number = lua_tonumber(L, 3);
	if (!fm_village::validId(id_text, id_length) || !std::isfinite(parent_number) ||
			std::floor(parent_number) != parent_number || !std::isfinite(child_number) ||
			std::floor(child_number) != child_number ||
			parent_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			parent_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max()) ||
			child_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			child_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.linkJobPrerequisite(std::string(id_text, id_length),
				static_cast<std::int64_t>(parent_number),
				static_cast<std::int64_t>(child_number), &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_unlink_job_prerequisite(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) || !lua_isnumber(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const lua_Number parent_number = lua_tonumber(L, 2);
	const lua_Number child_number = lua_tonumber(L, 3);
	if (!fm_village::validId(id_text, id_length) || !std::isfinite(parent_number) ||
			std::floor(parent_number) != parent_number || !std::isfinite(child_number) ||
			std::floor(child_number) != child_number ||
			parent_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			parent_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max()) ||
			child_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			child_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.unlinkJobPrerequisite(std::string(id_text, id_length),
				static_cast<std::int64_t>(parent_number),
				static_cast<std::int64_t>(child_number), &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_retire_job_prerequisite(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	std::size_t id_length = 0, kind_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *kind = lua_tolstring(L, 3, &kind_length);
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!fm_village::validId(id_text, id_length) || kind_length == 0 ||
			kind_length > 64 || !std::isfinite(job_number) ||
			std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.retireJobPrerequisite(std::string(id_text, id_length),
				static_cast<std::int64_t>(job_number),
				std::string_view(kind, kind_length), &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_add_job_prerequisite(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) || !lua_istable(L, 3) ||
			(!lua_isnoneornil(L, 4) && lua_type(L, 4) != LUA_TSTRING)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	std::size_t id_length = 0, resident_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const lua_Number parent_number = lua_tonumber(L, 2);
	const char *resident =
			lua_type(L, 4) == LUA_TSTRING ? lua_tolstring(L, 4, &resident_length) : "";
	const bool has_resident = !lua_isnoneornil(L, 4);
	if (!fm_village::validId(id_text, id_length) || !std::isfinite(parent_number) ||
			std::floor(parent_number) != parent_number ||
			parent_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			parent_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max()) ||
			resident_length > 64) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value job;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 3, job, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid prerequisite");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t assigned = 0;
	std::string error;
	if (!store.addJobPrerequisite(std::string(id_text, id_length), job,
				static_cast<std::int64_t>(parent_number),
				std::string_view(resident, resident_length), has_resident, assigned,
				&error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushinteger(L, assigned);
	return 1;
}

int ModApiFmMob::l_native_village_store_enqueue(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid job");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value job;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, job, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid job");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t assigned = 0;
	std::string error;
	if (!store.enqueue(std::string(id_text, id_length), job, assigned, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushinteger(L, assigned);
	return 1;
}

int ModApiFmMob::l_native_village_store_job_count(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING) {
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
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t count = 0;
	if (!store.jobCount(std::string(id_text, id_length), count)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, count);
	return 1;
}

int ModApiFmMob::l_native_village_store_add_resident(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			(!lua_isnoneornil(L, 3) && !lua_istable(L, 3)) ||
			lua_type(L, 4) != LUA_TSTRING || !lua_isboolean(L, 5) ||
			(!lua_isnoneornil(L, 6) && !lua_isnumber(L, 6))) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid resident");
		return 2;
	}
	std::size_t id_length = 0, resident_length = 0, role_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *resident = lua_tolstring(L, 2, &resident_length);
	const char *role = lua_tolstring(L, 4, &role_length);
	const bool homeless = lua_toboolean(L, 5) != 0;
	const bool has_now = !lua_isnoneornil(L, 6);
	double now = 0;
	if (has_now) {
		const lua_Number value = lua_tonumber(L, 6);
		if (!std::isfinite(value) || value < 0 ||
				value > static_cast<lua_Number>(std::numeric_limits<double>::max())) {
			lua_pushnil(L);
			lua_pushliteral(L, "invalid resident");
			return 2;
		}
		now = static_cast<double>(value);
	}
	if (!fm_village::validId(id_text, id_length) ||
			!fm_village::validId(resident, resident_length) ||
			!fm_village::validId(role, role_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid resident");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value bed;
	std::size_t nodes = 0;
	if (!lua_isnoneornil(L, 3) && !valueFromLua(L, 3, bed, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid resident");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.addResident(std::string(id_text, id_length),
				std::string_view(resident, resident_length), bed, homeless,
				std::string_view(role, role_length), has_now, now, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_ensure_stock_target(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_isnumber(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stock target");
		return 2;
	}
	std::size_t id_length = 0, item_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *item = lua_tolstring(L, 2, &item_length);
	const lua_Number needed = lua_tonumber(L, 3);
	if (!fm_village::validId(id_text, id_length) || item_length == 0 ||
			item_length > 64 || !std::isfinite(needed)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stock target");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.ensureStockTargetMin(std::string(id_text, id_length),
				std::string_view(item, item_length), static_cast<double>(needed),
				&error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_jobs(lua_State *L)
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
	std::vector<std::string> fields;
	const lua_Integer count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 2)), 64);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 2, index);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			fields.emplace_back(text, length);
		}
		lua_pop(L, 1);
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value value;
	if (!store.jobs(std::string(id_text, id_length), fields, value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_mark_exhausted_quarry(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid automatic quarry");
		return 2;
	}
	std::size_t id_length = 0, area_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *area = lua_tolstring(L, 2, &area_length);
	if (!fm_village::validId(id_text, id_length) || area_length == 0 ||
			area_length > 64) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid automatic quarry");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	bool added = false;
	std::string error;
	if (!store.markExhaustedAutoQuarry(std::string(id_text, id_length),
				std::string_view(area, area_length), added, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushinteger(L, added ? 1 : 0);
	return 1;
}

int ModApiFmMob::l_native_village_store_reconcile_crop_plant(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_isnumber(L, 2) ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid crop recovery action");
		return 2;
	}
	std::size_t id_length = 0, action_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *action = lua_tolstring(L, 3, &action_length);
	const lua_Number job_number = lua_tonumber(L, 2);
	if (!fm_village::validId(id_text, id_length) || action_length == 0 ||
			action_length > 16 || !std::isfinite(job_number) ||
			std::floor(job_number) != job_number ||
			job_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			job_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid crop recovery action");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.reconcileRegisteredCropPlant(std::string(id_text, id_length),
				static_cast<std::int64_t>(job_number),
				std::string_view(action, action_length), &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_mark_perimeter_salvage(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid perimeter salvage receipt");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value receipt;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, receipt, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid perimeter salvage receipt");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.markPerimeterSalvage(std::string(id_text, id_length), receipt, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_clear_returned_planting(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING ||
			(!lua_isnoneornil(L, 4) && !lua_isnumber(L, 4))) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid returned planting");
		return 2;
	}
	std::size_t id_length = 0, resident_length = 0, carried_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *resident = lua_tolstring(L, 2, &resident_length);
	const char *carried = lua_tolstring(L, 3, &carried_length);
	const bool has_delivery = !lua_isnoneornil(L, 4);
	std::int64_t delivery_job_id = 0;
	if (has_delivery) {
		const lua_Number value = lua_tonumber(L, 4);
		if (!std::isfinite(value) || std::floor(value) != value ||
				value < static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::min()) ||
				value > static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::max())) {
			lua_pushnil(L);
			lua_pushliteral(L, "invalid returned planting");
			return 2;
		}
		delivery_job_id = static_cast<std::int64_t>(value);
	}
	if (!fm_village::validId(id_text, id_length) ||
			!fm_village::validId(resident, resident_length) || carried_length > 256) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid returned planting");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.clearReturnedPlanting(std::string(id_text, id_length),
				std::string_view(resident, resident_length),
				std::string_view(carried, carried_length), delivery_job_id, has_delivery,
				&error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_clear_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid fields");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	std::vector<std::string> fields;
	const lua_Integer count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 2)), 64);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 2, index);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			fields.emplace_back(text, length);
		}
		lua_pop(L, 1);
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.clearVillageFields(std::string(id_text, id_length), fields, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_set_project_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING ||
			(lua_type(L, 2) != LUA_TSTRING && !lua_isnumber(L, 2)) ||
			!lua_istable(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid project");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	fm_value::Value project_id;
	if (lua_type(L, 2) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, 2, &length);
		project_id = fm_value::Value::text(std::string(text, length));
	} else {
		const lua_Number value = lua_tonumber(L, 2);
		if (!std::isfinite(value) || std::floor(value) != value ||
				value < static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::min()) ||
				value > static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::max())) {
			lua_pushnil(L);
			lua_pushliteral(L, "invalid project");
			return 2;
		}
		project_id = fm_value::Value::integer(static_cast<std::int64_t>(value));
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_value::Value fields;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 3, fields, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid project fields");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.setProjectFields(
				std::string(id_text, id_length), project_id, fields, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_clear_project_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING ||
			(lua_type(L, 2) != LUA_TSTRING && !lua_isnumber(L, 2)) ||
			!lua_istable(L, 3)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid project");
		return 2;
	}
	std::size_t id_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village id");
		return 2;
	}
	fm_value::Value project_id;
	if (lua_type(L, 2) == LUA_TSTRING) {
		std::size_t length = 0;
		const char *text = lua_tolstring(L, 2, &length);
		project_id = fm_value::Value::text(std::string(text, length));
	} else {
		const lua_Number value = lua_tonumber(L, 2);
		if (!std::isfinite(value) || std::floor(value) != value ||
				value < static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::min()) ||
				value > static_cast<lua_Number>(
								std::numeric_limits<std::int64_t>::max())) {
			lua_pushnil(L);
			lua_pushliteral(L, "invalid project");
			return 2;
		}
		project_id = fm_value::Value::integer(static_cast<std::int64_t>(value));
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	std::vector<std::string> fields;
	const lua_Integer count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 3)), 64);
	for (lua_Integer index = 1; index <= count; ++index) {
		lua_rawgeti(L, 3, index);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			fields.emplace_back(text, length);
		}
		lua_pop(L, 1);
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.clearProjectFields(
				std::string(id_text, id_length), project_id, fields, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}
