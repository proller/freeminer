// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_store_common.h"

int ModApiFmMob::l_native_village_store_get_stockpile(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stockpile request");
		return 2;
	}
	std::size_t id_length = 0, actor_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *actor = lua_tolstring(L, 2, &actor_length);
	if (!fm_village::validId(id_text, id_length) || actor_length > 64) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stockpile request");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value position_value;
	if (!store.field(std::string(id_text, id_length), "stockpile", position_value) ||
			!valueToLua(L, position_value, 0)) {
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	const int position = lua_gettop(L);
	const int base = position;

	// Node lookup.
	{
		const int temp = lua_gettop(L);
		if (!pushCoreFunction(L, "get_node_or_nil")) {
			lua_settop(L, temp);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
		lua_pushvalue(L, position);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_settop(L, temp);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
		lua_getfield(L, -1, "name");
		const bool correct =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string(lua_tostring(L, -1)) == "freeminer_villagers:stockpile";
		lua_pop(L, 1);
		lua_settop(L, temp);
		if (!correct) {
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
	}
	// Protection.
	{
		const int temp = lua_gettop(L);
		if (!pushCoreFunction(L, "is_protected")) {
			lua_settop(L, temp);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile protected");
			return 2;
		}
		lua_pushvalue(L, position);
		lua_pushlstring(L, actor, actor_length);
		const bool protected_stockpile =
				lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1);
		lua_settop(L, temp);
		if (protected_stockpile) {
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile protected");
			return 2;
		}
	}
	// Metadata and binding.
	const int meta_base = lua_gettop(L);
	if (!pushCoreFunction(L, "get_meta")) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	lua_pushvalue(L, position);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	const int meta = lua_gettop(L);
	lua_getfield(L, meta, "get_string");
	lua_pushvalue(L, meta);
	lua_pushliteral(L, "village_id");
	const bool string_ok = lua_pcall(L, 2, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING &&
						   std::string(lua_tostring(L, -1), lua_objlen(L, -1)) ==
								   std::string(id_text, id_length);
	lua_settop(L, meta);
	if (!string_ok) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile not bound");
		return 2;
	}
	lua_getfield(L, meta, "get_inventory");
	lua_pushvalue(L, meta);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	const int inventory = lua_gettop(L);
	lua_getfield(L, inventory, "get_size");
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_isnumber(L, -1) || lua_tonumber(L, -1) != 32) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stockpile inventory");
		return 2;
	}
	lua_settop(L, meta_base + 2);
	lua_newtable(L);
	const int result = lua_gettop(L);
	for (int index = 1; index <= 32; ++index) {
		lua_getfield(L, inventory, "get_stack");
		lua_pushvalue(L, inventory);
		lua_pushliteral(L, "main");
		lua_pushinteger(L, index);
		if (lua_pcall(L, 3, 1, 0) != 0 || lua_isnil(L, -1)) {
			lua_settop(L, meta_base);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
		const int stack = lua_gettop(L);
		lua_getfield(L, stack, "to_string");
		lua_pushvalue(L, stack);
		if (lua_pcall(L, 1, 1, 0) != 0 || lua_type(L, -1) != LUA_TSTRING) {
			lua_settop(L, meta_base);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
		lua_rawseti(L, result, index);
		lua_settop(L, stack - 1);
	}
	lua_settop(L, result);
	return 1;
}

int ModApiFmMob::l_native_village_store_bind_stockpile(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stockpile request");
		return 2;
	}
	std::size_t id_length = 0, actor_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *actor = lua_tolstring(L, 2, &actor_length);
	if (!fm_village::validId(id_text, id_length) || actor_length > 64) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stockpile request");
		return 2;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		lua_pushliteral(L, "village storage unavailable");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	fm_value::Value position_value;
	if (!store.field(std::string(id_text, id_length), "stockpile", position_value) ||
			!valueToLua(L, position_value, 0)) {
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	const int position = lua_gettop(L);
	const int base = position;
	// Node.
	{
		const int temp = lua_gettop(L);
		if (!pushCoreFunction(L, "get_node_or_nil")) {
			lua_settop(L, temp);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
		lua_pushvalue(L, position);
		if (lua_pcall(L, 1, 1, 0) != 0 || !lua_istable(L, -1)) {
			lua_settop(L, temp);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
		lua_getfield(L, -1, "name");
		const bool correct =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string(lua_tostring(L, -1)) == "freeminer_villagers:stockpile";
		lua_pop(L, 1);
		lua_settop(L, temp);
		if (!correct) {
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile unavailable");
			return 2;
		}
	}
	// Protection.
	{
		const int temp = lua_gettop(L);
		if (!pushCoreFunction(L, "is_protected")) {
			lua_settop(L, temp);
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile protected");
			return 2;
		}
		lua_pushvalue(L, position);
		lua_pushlstring(L, actor, actor_length);
		const bool protected_stockpile =
				lua_pcall(L, 2, 1, 0) != 0 || lua_toboolean(L, -1);
		lua_settop(L, temp);
		if (protected_stockpile) {
			lua_pushnil(L);
			lua_pushliteral(L, "stockpile protected");
			return 2;
		}
	}
	// Metadata.
	const int meta_base = lua_gettop(L);
	if (!pushCoreFunction(L, "get_meta")) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	lua_pushvalue(L, position);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	const int meta = lua_gettop(L);
	lua_getfield(L, meta, "get_string");
	lua_pushvalue(L, meta);
	lua_pushliteral(L, "village_id");
	const bool owner_ok = lua_pcall(L, 2, 1, 0) == 0 && lua_type(L, -1) == LUA_TSTRING;
	const std::string owner =
			owner_ok ? std::string(lua_tostring(L, -1), lua_objlen(L, -1))
					 : std::string();
	lua_settop(L, meta);
	if (!owner_ok || (!owner.empty() && owner != std::string(id_text, id_length))) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile already bound");
		return 2;
	}
	lua_getfield(L, meta, "get_inventory");
	lua_pushvalue(L, meta);
	if (lua_pcall(L, 1, 1, 0) != 0 || lua_isnil(L, -1)) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	const int inventory = lua_gettop(L);
	lua_getfield(L, inventory, "get_size");
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	if (lua_pcall(L, 2, 1, 0) != 0 || !lua_isnumber(L, -1) || lua_tonumber(L, -1) != 32) {
		lua_settop(L, meta_base);
		lua_pushnil(L);
		lua_pushliteral(L, "invalid stockpile inventory");
		return 2;
	}
	lua_settop(L, meta_base + 1);
	const int meta_index = lua_gettop(L);
	auto set_string = [&](const char *key, const char *value) {
		lua_getfield(L, meta_index, "set_string");
		lua_pushvalue(L, meta_index);
		lua_pushstring(L, key);
		lua_pushstring(L, value);
		return lua_pcall(L, 3, 0, 0) == 0;
	};
	const std::string id(id_text, id_length);
	if (!set_string("village_id", id.c_str()) ||
			!set_string("infotext", ("Village Stockpile: " + id).c_str())) {
		lua_settop(L, base);
		lua_pushnil(L);
		lua_pushliteral(L, "stockpile unavailable");
		return 2;
	}
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_set_village_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village fields");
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
	fm_value::Value fields;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 2, fields, 0, nodes)) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid village fields");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::string error;
	if (!store.setVillageFields(std::string(id_text, id_length), fields, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_store_clear_resident_fields(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			!lua_istable(L, 3)) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::size_t id_length = 0, resident_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *resident = lua_tolstring(L, 2, &resident_length);
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushboolean(L, false);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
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
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	lua_pushboolean(L, store.clearResidentFields(std::string(id_text, id_length),
							   std::string_view(resident, resident_length), fields));
	return 1;
}

int ModApiFmMob::l_native_village_store_append_job_to_source(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_isnumber(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING || lua_type(L, 5) != LUA_TSTRING) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid source delivery");
		return 2;
	}
	std::size_t id_length = 0, resident_length = 0, actor_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *resident = lua_tolstring(L, 4, &resident_length);
	const char *actor = lua_tolstring(L, 5, &actor_length);
	const lua_Number source_number = lua_tonumber(L, 3);
	if (!fm_village::validId(id_text, id_length) || !std::isfinite(source_number) ||
			std::floor(source_number) != source_number ||
			source_number <
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::min()) ||
			source_number >
					static_cast<lua_Number>(std::numeric_limits<std::int64_t>::max())) {
		lua_pushnil(L);
		lua_pushliteral(L, "invalid source delivery");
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
		lua_pushliteral(L, "invalid source delivery");
		return 2;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t assigned = 0;
	std::string error;
	if (!store.appendJobToSource(std::string(id_text, id_length), job,
				static_cast<std::int64_t>(source_number),
				std::string_view(resident, resident_length),
				std::string_view(actor, actor_length), assigned, &error)) {
		lua_pushnil(L);
		lua_pushlstring(L, error.data(), error.size());
		return 2;
	}
	lua_pushinteger(L, assigned);
	return 1;
}

int ModApiFmMob::l_native_village_store_fields(lua_State *L)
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
	if (!store.fields(std::string(id_text, id_length), fields, value) ||
			!valueToLua(L, value, 0)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_village_store_job_id(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING ||
			(!lua_isnil(L, 5) && lua_type(L, 5) != LUA_TSTRING)) {
		lua_pushnil(L);
		return 1;
	}
	std::size_t id_length = 0, kind_length = 0, field1_length = 0, field2_length = 0;
	const char *id_text = lua_tolstring(L, 1, &id_length);
	const char *kind = lua_tolstring(L, 2, &kind_length);
	const char *field1 = lua_tolstring(L, 3, &field1_length);
	const char *field2 =
			lua_type(L, 5) == LUA_TSTRING ? lua_tolstring(L, 5, &field2_length) : "";
	if (!fm_village::validId(id_text, id_length)) {
		lua_pushnil(L);
		return 1;
	}
	ModStorageDatabase *database = storageDatabase(L);
	if (!database) {
		lua_pushnil(L);
		return 1;
	}
	fm_value::Value value1, value2;
	std::size_t nodes = 0;
	if (!valueFromLua(L, 4, value1, 0, nodes) || !valueFromLua(L, 6, value2, 0, nodes)) {
		lua_pushnil(L);
		return 1;
	}
	fm_village::Store store(database, FM_VILLAGE_MOD_NAME);
	std::int64_t found = 0;
	if (!store.jobId(std::string(id_text, id_length), std::string_view(kind, kind_length),
				std::string_view(field1, field1_length), value1,
				std::string_view(field2, field2_length), value2, found)) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, found);
	return 1;
}
