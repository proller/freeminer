// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <initializer_list>
#include <string>
#include <string_view>

namespace
{
bool pushCoreFunction(lua_State *L, const char *name)
{
	lua_getglobal(L, "core");
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	return lua_isfunction(L, -1);
}

bool callCore(lua_State *L, const char *name, int arguments, int results)
{
	if (!pushCoreFunction(L, name)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool callTable(lua_State *L, int table, const char *name, int arguments, int results)
{
	lua_getfield(L, table, name);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_insert(L, lua_gettop(L) - arguments);
	lua_call(L, arguments, results);
	return true;
}

bool itemString(lua_State *L, int stack, std::string *encoded)
{
	if (stack < 0 && stack > LUA_REGISTRYINDEX)
		stack = lua_gettop(L) + stack + 1;
	lua_getfield(L, stack, "to_string");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	*encoded = lua_tostring(L, -1);
	lua_pop(L, 1);
	return true;
}

bool readInventoryStack(
		lua_State *L, int inventory, lua_Integer index, std::string *encoded)
{
	const int base = lua_gettop(L);
	lua_getfield(L, inventory, "get_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	lua_pushinteger(L, index);
	lua_call(L, 3, 1);
	const bool result = itemString(L, -1, encoded);
	lua_settop(L, base);
	return result;
}

bool makeItemStack(lua_State *L, const std::string &encoded)
{
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushlstring(L, encoded.data(), encoded.size());
	lua_call(L, 1, 1);
	return true;
}

bool writeInventoryStack(
		lua_State *L, int inventory, lua_Integer index, const std::string &encoded)
{
	const int base = lua_gettop(L);
	if (!makeItemStack(L, encoded))
		return false;
	const int stack = lua_gettop(L);
	lua_getfield(L, inventory, "set_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	lua_pushinteger(L, index);
	lua_pushvalue(L, stack);
	lua_call(L, 4, 0);
	lua_settop(L, base);
	return true;
}

bool fieldString(lua_State *L, int table, const char *field, std::string *value)
{
	lua_getfield(L, table, field);
	if (lua_type(L, -1) != LUA_TSTRING) {
		lua_pop(L, 1);
		return false;
	}
	*value = lua_tostring(L, -1);
	lua_pop(L, 1);
	return true;
}

void pushWait(lua_State *L)
{
	lua_pushliteral(L, "wait");
}

void pushFieldList(lua_State *L, std::initializer_list<const char *> fields)
{
	lua_createtable(L, static_cast<int>(fields.size()), 0);
	int index = 1;
	for (const char *field : fields) {
		lua_pushstring(L, field);
		lua_rawseti(L, -2, index++);
	}
}
} // namespace

int ModApiFmMob::l_native_mob_reconcile_processing_prepare(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3))
		return 0;
	lua_getfield(L, 2, "processing_phase");
	const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
						  std::string_view(lua_tostring(L, -1)) == "prepared";
	lua_pop(L, 1);
	if (!prepared)
		return 0;
	if (!lua_istable(L, 4)) {
		lua_pushliteral(L, "wait");
		return 1;
	}
	luaL_checkstack(L, 20, "processing prepare recovery stack");
	lua_pushvalue(L, 4);
	lua_getfield(L, 2, "slots");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	lua_getfield(L, 2, "output_slot");
	if (!callCore(L, "native_mob_processing_journal_state", 3, 2)) {
		lua_pop(L, 3);
		lua_pushliteral(L, "wait");
		return 1;
	}
	const bool unchanged = lua_toboolean(L, -2) != 0;
	const bool committed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	lua_getfield(L, 3, "carried");
	const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) != 0;
	lua_pop(L, 1);
	if (unchanged && !carrying) {
		const int base = lua_gettop(L);
		lua_pushvalue(L, 1);
		lua_getfield(L, 2, "id");
		pushFieldList(L, {"slots", "output_slot", "processing_phase"});
		if (!callCore(L, "native_village_store_clear_job_fields", 3, 1) ||
				!lua_toboolean(L, -1)) {
			lua_settop(L, base);
			lua_pushliteral(L, "wait");
			return 1;
		}
		lua_pop(L, 1);
		for (const char *field : {"slots", "output_slot", "processing_phase"}) {
			lua_pushnil(L);
			lua_setfield(L, 2, field);
		}
		return 0;
	}
	if (!committed || carrying) {
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, 1);
	const int base = lua_gettop(L) - 1;
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 1);
	lua_pushliteral(L, "committed");
	lua_setfield(L, -2, "processing_phase");
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pop(L, 1);
	lua_pushliteral(L, "committed");
	lua_setfield(L, 2, "processing_phase");
	lua_pushliteral(L, "wait");
	return 1;
}

int ModApiFmMob::l_native_mob_recover_committed_processing(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4))
		return 0;
	lua_getfield(L, 2, "processing_phase");
	const bool committed_phase = lua_type(L, -1) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, -1)) == "committed";
	lua_pop(L, 1);
	lua_getfield(L, 2, "processed");
	const bool processed = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!committed_phase || processed)
		return 0;
	luaL_checkstack(L, 24, "committed processing recovery stack");
	lua_pushvalue(L, 4);
	lua_getfield(L, 2, "slots");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
	}
	lua_getfield(L, 2, "output_slot");
	if (!callCore(L, "native_mob_processing_journal_state", 3, 2)) {
		lua_pop(L, 3);
		lua_pushliteral(L, "wait");
		return 1;
	}
	const bool journal_committed = lua_toboolean(L, -1) != 0;
	lua_pop(L, 2);
	lua_getfield(L, 3, "carried");
	const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) != 0;
	lua_pop(L, 1);
	if (!journal_committed || carrying) {
		lua_pushliteral(L, "wait");
		return 1;
	}
	const int base = lua_gettop(L);
	lua_getfield(L, 2, "output_slot");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	const int output_slot = lua_gettop(L);
	lua_getfield(L, output_slot, "index");
	if (!lua_isnumber(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	const lua_Integer slot = lua_tointeger(L, -1);
	lua_pop(L, 1);
	lua_pushvalue(L, 5);
	if (!callCore(L, "get_meta", 1, 1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	const int meta = lua_gettop(L);
	lua_getfield(L, meta, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, meta);
	lua_call(L, 1, 1);
	if (!lua_istable(L, -1) && !lua_isuserdata(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	const int inventory = lua_gettop(L);
	lua_getfield(L, inventory, "get_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	lua_pushinteger(L, slot);
	lua_call(L, 3, 1);
	const int result_stack = lua_gettop(L);
	lua_getglobal(L, "ItemStack");
	lua_getfield(L, 2, "output");
	if (!lua_isfunction(L, -2) || lua_type(L, -1) != LUA_TSTRING) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_call(L, 1, 1);
	const int output_stack = lua_gettop(L);
	auto stackField = [L](int stack, const char *method, bool count) {
		lua_getfield(L, stack, method);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			return count ? lua_Integer{0} : lua_Integer{-1};
		}
		lua_pushvalue(L, stack);
		lua_call(L, 1, 1);
		const lua_Integer value = count							   ? lua_tointeger(L, -1)
								  : lua_type(L, -1) == LUA_TSTRING ? 1
																   : 0;
		lua_pop(L, 1);
		return value;
	};
	const lua_Integer result_count = stackField(result_stack, "get_count", true);
	const lua_Integer output_count = stackField(output_stack, "get_count", true);
	lua_getfield(L, result_stack, "get_name");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, result_stack);
	lua_call(L, 1, 1);
	const bool result_name_matches = lua_type(L, -1) == LUA_TSTRING;
	std::string result_name;
	if (result_name_matches)
		result_name = lua_tostring(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, output_stack, "get_name");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, output_stack);
	lua_call(L, 1, 1);
	const bool output_name_matches = lua_type(L, -1) == LUA_TSTRING &&
									 result_name_matches &&
									 result_name == lua_tostring(L, -1);
	lua_pop(L, 1);
	if (!output_name_matches || result_count < output_count) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_getfield(L, result_stack, "take_item");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, result_stack);
	lua_pushinteger(L, output_count);
	lua_call(L, 2, 0);
	lua_getfield(L, inventory, "set_stack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, inventory);
	lua_pushliteral(L, "main");
	lua_pushinteger(L, slot);
	lua_pushvalue(L, result_stack);
	lua_call(L, 4, 0);
	lua_getfield(L, 2, "output");
	lua_pushvalue(L, -1);
	lua_setfield(L, 2, "processed");
	lua_pushvalue(L, 6);
	lua_setfield(L, 2, "resident");
	lua_pushvalue(L, -1);
	lua_setfield(L, 3, "carried");
	lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_getfield(L, 2, "id");
	lua_createtable(L, 0, 2);
	lua_getfield(L, 2, "output");
	lua_setfield(L, -2, "processed");
	lua_pushvalue(L, 6);
	lua_setfield(L, -2, "resident");
	const bool job_saved = callCore(L, "native_village_store_set_job_fields", 3, 1) &&
						   lua_toboolean(L, -1);
	if (job_saved)
		lua_pop(L, 1);
	bool resident_saved = false;
	if (job_saved) {
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 6);
		lua_createtable(L, 0, 1);
		lua_getfield(L, 2, "output");
		lua_setfield(L, -2, "carried");
		resident_saved = callCore(L, "native_village_store_set_resident_fields", 3, 1) &&
						 lua_toboolean(L, -1);
		if (resident_saved)
			lua_pop(L, 1);
	}
	if (!job_saved || !resident_saved) {
		lua_getfield(L, output_slot, "after");
		if (lua_type(L, -1) == LUA_TSTRING) {
			lua_getglobal(L, "ItemStack");
			lua_pushvalue(L, -2);
			lua_call(L, 1, 1);
			lua_getfield(L, inventory, "set_stack");
			lua_pushvalue(L, inventory);
			lua_pushliteral(L, "main");
			lua_pushinteger(L, slot);
			lua_pushvalue(L, -5);
			lua_call(L, 4, 0);
		}
	}
	lua_pushliteral(L, "wait");
	return 1;
}

int ModApiFmMob::l_native_mob_commit_processing_inventory(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			lua_type(L, 4) != LUA_TSTRING || !lua_istable(L, 5) ||
			(!lua_istable(L, 6) && !lua_isuserdata(L, 6))) {
		pushWait(L);
		return 1;
	}
	luaL_checkstack(L, 24, "processing inventory commit stack");
	const int village_id = 1, job = 2, resident = 3, resident_id = 4, slots = 5,
			  inventory = 6;
	lua_getfield(L, job, "output_slot");
	if (!lua_istable(L, -1)) {
		pushWait(L);
		return 1;
	}
	const int output_slot = lua_gettop(L);
	lua_getfield(L, output_slot, "index");
	if (!lua_isnumber(L, -1)) {
		pushWait(L);
		return 1;
	}
	const lua_Integer destination = lua_tointeger(L, -1);
	lua_pop(L, 1);

	std::string value;
	lua_pushnil(L);
	while (lua_next(L, slots)) {
		std::string expected, actual;
		if (!lua_isnumber(L, -2) || !lua_istable(L, -1) ||
				!fieldString(L, -1, "before", &expected) ||
				!readInventoryStack(L, inventory, lua_tointeger(L, -2), &actual)) {
			lua_pop(L, 2);
			pushWait(L);
			return 1;
		}
		if (actual != expected) {
			lua_pop(L, 2);
			pushWait(L);
			return 1;
		}
		lua_pop(L, 1);
	}

	std::string destination_before;
	bool has_destination_before = false;
	lua_rawgeti(L, slots, destination);
	if (lua_istable(L, -1))
		has_destination_before = fieldString(L, -1, "before", &destination_before);
	lua_pop(L, 1);
	if (!has_destination_before)
		has_destination_before =
				fieldString(L, output_slot, "before", &destination_before);
	if (!has_destination_before) {
		pushWait(L);
		return 1;
	}
	std::string destination_actual;
	if (!readInventoryStack(L, inventory, destination, &destination_actual) ||
			destination_actual != destination_before) {
		pushWait(L);
		return 1;
	}

	lua_pushnil(L);
	while (lua_next(L, slots)) {
		const lua_Integer index = lua_tointeger(L, -2);
		std::string after;
		if (!lua_istable(L, -1) || !fieldString(L, -1, "after", &after) ||
				!writeInventoryStack(L, inventory, index, after)) {
			lua_pop(L, 2);
			pushWait(L);
			return 1;
		}
		lua_pop(L, 1);
	}
	std::string result_after;
	if (!fieldString(L, output_slot, "after", &result_after) ||
			!writeInventoryStack(L, inventory, destination, result_after)) {
		pushWait(L);
		return 1;
	}
	std::string portable;
	if (!readInventoryStack(L, inventory, destination, &portable) ||
			portable != result_after) {
		pushWait(L);
		return 1;
	}
	if (!fieldString(L, job, "output", &value) || !makeItemStack(L, value)) {
		pushWait(L);
		return 1;
	}
	const int output_stack = lua_gettop(L);
	lua_getfield(L, output_stack, "get_count");
	if (!lua_isfunction(L, -1)) {
		pushWait(L);
		return 1;
	}
	lua_pushvalue(L, output_stack);
	lua_call(L, 1, 1);
	if (!lua_isnumber(L, -1)) {
		pushWait(L);
		return 1;
	}
	const lua_Integer output_count = lua_tointeger(L, -1);
	lua_pop(L, 1);
	if (output_count < 1) {
		pushWait(L);
		return 1;
	}
	std::string committed_after;
	if (!readInventoryStack(L, inventory, destination, &portable)) {
		pushWait(L);
		return 1;
	}
	const int stack_base = lua_gettop(L);
	if (!makeItemStack(L, portable)) {
		pushWait(L);
		return 1;
	}
	const int result_stack = lua_gettop(L);
	lua_getfield(L, result_stack, "take_item");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, stack_base);
		pushWait(L);
		return 1;
	}
	lua_pushvalue(L, result_stack);
	lua_pushinteger(L, output_count);
	lua_call(L, 2, 0);
	if (!itemString(L, result_stack, &committed_after) ||
			!writeInventoryStack(L, inventory, destination, committed_after)) {
		lua_settop(L, stack_base);
		pushWait(L);
		return 1;
	}
	lua_pushlstring(L, committed_after.data(), committed_after.size());
	lua_setfield(L, output_slot, "after");
	lua_pushliteral(L, "committed");
	lua_setfield(L, job, "processing_phase");
	lua_getfield(L, job, "output");
	lua_pushvalue(L, -1);
	lua_setfield(L, job, "processed");
	lua_pushvalue(L, resident_id);
	lua_setfield(L, job, "resident");
	lua_pushvalue(L, -1);
	lua_setfield(L, resident, "carried");
	lua_pop(L, 1);

	const int save_base = lua_gettop(L);
	lua_pushvalue(L, village_id);
	lua_getfield(L, job, "id");
	lua_createtable(L, 0, 4);
	lua_pushvalue(L, output_slot);
	lua_setfield(L, -2, "output_slot");
	lua_pushliteral(L, "committed");
	lua_setfield(L, -2, "processing_phase");
	lua_getfield(L, job, "output");
	lua_setfield(L, -2, "processed");
	lua_pushvalue(L, resident_id);
	lua_setfield(L, -2, "resident");
	const bool job_saved = callCore(L, "native_village_store_set_job_fields", 3, 1) &&
						   lua_toboolean(L, -1);
	if (job_saved)
		lua_pop(L, 1);
	bool resident_saved = false;
	if (job_saved) {
		lua_pushvalue(L, village_id);
		lua_pushvalue(L, resident_id);
		lua_createtable(L, 0, 1);
		lua_getfield(L, job, "output");
		lua_setfield(L, -2, "carried");
		resident_saved = callCore(L, "native_village_store_set_resident_fields", 3, 1) &&
						 lua_toboolean(L, -1);
		if (resident_saved)
			lua_pop(L, 1);
	}
	if (!job_saved || !resident_saved) {
		lua_settop(L, save_base);
		writeInventoryStack(L, inventory, destination, result_after);
		lua_pushlstring(L, result_after.data(), result_after.size());
		lua_setfield(L, output_slot, "after");
		lua_pushliteral(L, "prepared");
		lua_setfield(L, job, "processing_phase");
		lua_pushnil(L);
		lua_setfield(L, job, "processed");
		lua_pushnil(L);
		lua_setfield(L, job, "resident");
		lua_pushliteral(L, "");
		lua_setfield(L, resident, "carried");
	}
	pushWait(L);
	return 1;
}

int ModApiFmMob::l_native_mob_processed_processing_status(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING || !lua_istable(L, 4) || !lua_istable(L, 5)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	lua_getfield(L, 4, "delivery_complete");
	const bool delivered = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_getfield(L, 5, "carried");
	const bool carried_empty = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) == 0;
	lua_pop(L, 1);
	lua_getfield(L, 5, "transfer");
	const bool transferring = !lua_isnil(L, -1) && lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (delivered && carried_empty && !transferring) {
		lua_pushliteral(L, "done");
		return 1;
	}
	lua_getfield(L, 1, "queue_delivery");
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, 2);
		lua_pushvalue(L, 3);
		lua_getfield(L, 4, "actor");
		lua_getfield(L, 4, "id");
		lua_call(L, 4, 1);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
		lua_pushliteral(L, "retry");
	return 1;
}

int ModApiFmMob::l_native_mob_processing_queue_api(lua_State *L)
{
	lua_pushvalue(L, lua_upvalueindex(1));
	for (int index = 1; index <= 3; ++index)
		lua_pushvalue(L, index);
	if (!callCore(L, "native_mob_queue_processing", 4, 1)) {
		lua_pushnil(L);
		return 1;
	}
	return 1;
}

int ModApiFmMob::l_native_mob_register_processing_api(lua_State *L)
{
	if (!lua_istable(L, 1))
		return luaL_argerror(L, 1, "village API table expected");
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_mob_find_processing_recipe");
	if (lua_isfunction(L, -1))
		lua_setfield(L, 1, "find_processing_recipe");
	else
		lua_pop(L, 1);
	lua_pushvalue(L, 1);
	lua_pushcclosure(L, l_native_mob_processing_queue_api, 1);
	lua_setfield(L, 1, "queue_processing");
	lua_pop(L, 1); // core
	lua_getfield(L, 1, "register_job_handler");
	if (!lua_isfunction(L, -1))
		return luaL_error(L, "village job-handler registration is unavailable");
	lua_pushliteral(L, "process");
	lua_pushvalue(L, 1);
	pushFieldList(L, {"actor", "delivery_complete", "delivery_job_id", "id", "input",
							 "input_count", "inputs", "output", "output_slot",
							 "processed", "processing_phase", "resident", "slots"});
	lua_pushcclosure(L, l_native_mob_processing_job_handler, 2);
	lua_call(L, 2, 0);
	return 0;
}

int ModApiFmMob::l_native_mob_processing_job_handler(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int fields = lua_upvalueindex(2);
	if (lua_type(L, 3) != LUA_TSTRING || lua_type(L, 4) != LUA_TSTRING ||
			!lua_istable(L, 5)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	luaL_checkstack(L, 48, "native processing job handler stack");
	lua_pushvalue(L, 3);
	lua_getfield(L, 5, "job_id");
	lua_pushvalue(L, fields);
	if (!callCore(L, "native_village_store_job_fields", 3, 1) || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "retry");
		return 1;
	}
	const int job = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	if (!callCore(L, "native_village_store_resident", 2, 1) || !lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushliteral(L, "retry");
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_getfield(L, 5, "job_id");
	lua_getfield(L, 5, "token");
	if (!callTable(L, api, "has_job_lease", 4, 1) || !lua_toboolean(L, -1)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	lua_getfield(L, job, "actor");
	const int transfer_base = lua_gettop(L) - 3;
	const bool did_resolve_transfer = callTable(L, api, "resolve_transfer", 3, 1);
	const bool transfer_resolved = did_resolve_transfer && lua_toboolean(L, -1) != 0;
	lua_settop(L, transfer_base);
	if (transfer_resolved) {
		lua_pushvalue(L, 3);
		lua_getfield(L, 5, "job_id");
		lua_pushvalue(L, fields);
		callCore(L, "native_village_store_job_fields", 3, 1);
		if (lua_istable(L, -1))
			lua_replace(L, job);
		else
			lua_pop(L, 1);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		callCore(L, "native_village_store_resident", 2, 1);
		if (lua_istable(L, -1))
			lua_replace(L, resident);
		else
			lua_pop(L, 1);
	}
	lua_pushvalue(L, 3);
	lua_pushliteral(L, "stockpile");
	if (!callCore(L, "native_village_store_field", 2, 1))
		lua_pushnil(L);
	const int stockpile_pos = lua_gettop(L);
	lua_getfield(L, resident, "transfer");
	const bool transferring = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (transferring) {
		lua_pushliteral(L, "wait");
		return 1;
	}
	auto pushStockpile = [&]() {
		lua_pushvalue(L, 3);
		lua_getfield(L, job, "actor");
		return callTable(L, api, "get_stockpile", 2, 1);
	};
	lua_getfield(L, job, "processing_phase");
	const bool has_phase = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, job, "processed");
	const bool processed = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (has_phase && !processed) {
		if (!pushStockpile() || lua_isnil(L, -1)) {
			lua_pushliteral(L, "wait");
			return 1;
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, job, "processing_phase");
	const bool committed_phase = lua_type(L, -1) == LUA_TSTRING &&
								 std::string_view(lua_tostring(L, -1)) == "committed";
	lua_pop(L, 1);
	if (committed_phase && !processed) {
		if (!pushStockpile() || lua_isnil(L, -1)) {
			lua_pushliteral(L, "wait");
			return 1;
		}
		const int current = lua_gettop(L);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, job);
		lua_pushvalue(L, resident);
		lua_pushvalue(L, current);
		lua_pushvalue(L, stockpile_pos);
		lua_pushvalue(L, 4);
		callCore(L, "native_mob_recover_committed_processing", 6, 1);
		return 1;
	}
	if (processed) {
		lua_pushvalue(L, api);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, job);
		lua_pushvalue(L, resident);
		callCore(L, "native_mob_processed_processing_status", 5, 1);
		return 1;
	}
	lua_getfield(L, job, "processing_phase");
	const bool prepared_phase = lua_type(L, -1) == LUA_TSTRING &&
								std::string_view(lua_tostring(L, -1)) == "prepared";
	lua_pop(L, 1);
	if (prepared_phase) {
		if (!pushStockpile() || lua_isnil(L, -1)) {
			lua_pushliteral(L, "wait");
			return 1;
		}
		const int current = lua_gettop(L);
		lua_pushvalue(L, 3);
		lua_pushvalue(L, job);
		lua_pushvalue(L, resident);
		lua_pushvalue(L, current);
		if (callCore(L, "native_mob_reconcile_processing_prepare", 4, 1) &&
				lua_type(L, -1) == LUA_TSTRING)
			return 1;
		lua_pop(L, 1);
	}
	lua_getfield(L, resident, "carried");
	const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) != 0;
	lua_pop(L, 1);
	if (carrying) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	if (!pushStockpile() || lua_isnil(L, -1)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	const int stock = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_getfield(L, job, "actor");
	if (!callTable(L, api, "get_stockpile_slot_locks", 2, 1) || lua_isnil(L, -1)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	const int locks = lua_gettop(L);
	lua_getfield(L, job, "inputs");
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		lua_getfield(L, job, "input");
	}
	lua_getfield(L, job, "input_count");
	if (!callCore(L, "native_mob_normalize_processing_inputs", 2, 1) ||
			!lua_istable(L, -1)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	const int remaining = lua_gettop(L);
	lua_pushvalue(L, stock);
	lua_pushvalue(L, locks);
	lua_pushvalue(L, remaining);
	lua_getfield(L, job, "output");
	if (!callCore(L, "native_mob_plan_processing_slots", 4, 1) || !lua_istable(L, -1)) {
		lua_pushliteral(L, "retry");
		return 1;
	}
	const int plan = lua_gettop(L);
	lua_getfield(L, plan, "slots");
	lua_setfield(L, job, "slots");
	lua_getfield(L, plan, "output_slot");
	lua_setfield(L, job, "output_slot");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, job, "processing_phase");
	lua_pushvalue(L, 3);
	lua_getfield(L, job, "id");
	lua_createtable(L, 0, 3);
	lua_getfield(L, job, "slots");
	lua_setfield(L, -2, "slots");
	lua_getfield(L, job, "output_slot");
	lua_setfield(L, -2, "output_slot");
	lua_pushliteral(L, "prepared");
	lua_setfield(L, -2, "processing_phase");
	if (!callCore(L, "native_village_store_set_job_fields", 3, 1) ||
			!lua_toboolean(L, -1)) {
		lua_pushnil(L);
		lua_setfield(L, job, "slots");
		lua_pushnil(L);
		lua_setfield(L, job, "output_slot");
		lua_pushnil(L);
		lua_setfield(L, job, "processing_phase");
		lua_pushliteral(L, "retry");
		return 1;
	}
	lua_pop(L, 1);
	lua_pushvalue(L, stockpile_pos);
	if (!callCore(L, "get_meta", 1, 1)) {
		lua_pushliteral(L, "wait");
		return 1;
	}
	const int meta = lua_gettop(L);
	lua_getfield(L, meta, "get_inventory");
	if (!lua_isfunction(L, -1)) {
		lua_pushliteral(L, "wait");
		return 1;
	}
	lua_pushvalue(L, meta);
	lua_call(L, 1, 1);
	const int inventory = lua_gettop(L);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, job);
	lua_pushvalue(L, resident);
	lua_pushvalue(L, 4);
	lua_getfield(L, job, "slots");
	lua_pushvalue(L, inventory);
	callCore(L, "native_mob_commit_processing_inventory", 6, 1);
	return 1;
}
