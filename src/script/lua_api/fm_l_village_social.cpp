// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_needs_common.h"

int ModApiFmVillagePlanning::l_native_village_resident_dialog_text(lua_State *L)
{
	luaL_checkstack(L, 24, "native resident dialog text stack");
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_isstring(L, 3) ||
			!lua_isstring(L, 4) || !lua_istable(L, 5) || !lua_isstring(L, 6) ||
			!lua_isnumber(L, 7))
		return luaL_error(L, "invalid native resident dialog text arguments");
	const int api = 1;
	const int village = 2;
	const int village_id = 3;
	const int resident_id = 4;
	const int resident = 5;
	const int name = 6;
	const double familiarity = lua_tonumber(L, 7);
	auto string_field = [&](int table, const char *field) {
		lua_getfield(L, table, field);
		std::string value;
		if (lua_type(L, -1) == LUA_TSTRING)
			value = lua_tostring(L, -1);
		lua_pop(L, 1);
		return value;
	};
	auto number_text = [&](double value) {
		lua_pushnumber(L, value);
		size_t length = 0;
		const char *text = lua_tolstring(L, -1, &length);
		std::string result = text ? std::string(text, length) : std::string();
		lua_pop(L, 1);
		return result;
	};
	std::string current_work = "ready to help";
	if (call_api(L, api, "get_resident_job", {village_id, resident_id}, 1)) {
		if (lua_istable(L, -1)) {
			const std::string kind = string_field(absolute_index(L, -1), "kind");
			if (!kind.empty()) {
				current_work = kind;
				std::replace(current_work.begin(), current_work.end(), '_', ' ');
			}
		}
		lua_pop(L, 1);
	} else if (lua_gettop(L) > 7) {
		lua_pop(L, 1);
	}
	const std::string player_name = lua_tostring(L, name);
	const std::string resident_name = [&]() {
		lua_getfield(L, resident, "name");
		const char *name_text = lua_toboolean(L, -1) ? lua_tostring(L, -1) : nullptr;
		std::string result = name_text ? name_text : lua_tostring(L, resident_id);
		lua_pop(L, 1);
		return result;
	}();
	const std::string role = string_field(resident, "role");
	std::string greeting;
	if (familiarity >= 5.0)
		greeting = "It is always good to see you, " + player_name + ".";
	else if (familiarity >= 2.0)
		greeting = "Good to see you again, " + player_name + ".";
	else
		greeting = "Hello " + player_name + ".";
	greeting += " My name is " + resident_name + ". I am a " + role + ", " +
				current_work + ".";
	std::string needs;
	lua_getfield(L, village, "request");
	if (lua_istable(L, -1)) {
		const int request = absolute_index(L, -1);
		lua_getfield(L, request, "contributed");
		const bool has_contributed = lua_isnumber(L, -1);
		const double contributed = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, request, "quantity");
		const bool has_quantity = lua_isnumber(L, -1);
		const double quantity = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (has_contributed && has_quantity && contributed < quantity) {
			lua_getfield(L, request, "item");
			const std::string item =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : std::string();
			lua_pop(L, 1);
			needs = "The village needs " + number_text(quantity - contributed) + " " +
					item +
					". Deliver one while holding it; supplies go to the stockpile.";
		}
	}
	lua_pop(L, 1);
	if (needs.empty() && role == "builder") {
		if (call_api(L, api, "get_build_bill", {village_id}, 1)) {
			if (lua_istable(L, -1)) {
				const int bills = absolute_index(L, -1);
				std::map<std::string, double> needed;
				const std::size_t bill_count = lua_objlen(L, bills);
				for (std::size_t index = 1; index <= bill_count; ++index) {
					lua_rawgeti(L, bills, static_cast<int>(index));
					if (lua_istable(L, -1)) {
						const int bill = absolute_index(L, -1);
						lua_pushnil(L);
						while (lua_next(L, bill) != 0) {
							if (lua_type(L, -2) == LUA_TSTRING && lua_isnumber(L, -1)) {
								const std::string item = lua_tostring(L, -2);
								const double count = lua_tonumber(L, -1);
								if (item != "actor" && item != "project" && count > 0.0)
									needed[item] += count;
							}
							lua_pop(L, 1);
						}
					}
					lua_pop(L, 1);
				}
				std::string materials;
				int material_count = 0;
				for (const auto &[item, count] : needed) {
					if (material_count >= 4)
						break;
					if (!materials.empty())
						materials += ", ";
					materials += number_text(count) + " " + item;
					++material_count;
				}
				if (!materials.empty())
					needs = "I am working on village construction. The next steps need " +
							materials + ". Current work: " + current_work + ".";
			}
			lua_pop(L, 1);
		} else if (lua_gettop(L) > 7) {
			lua_pop(L, 1);
		}
	}
	if (needs.empty()) {
		if (role == "farmer")
			needs = "I tend the village field and keep seed available for the next planting.";
		else if (role == "lumberjack")
			needs = "I gather wood and replant the trees we harvest.";
		else if (role == "miner")
			needs = "I gather stone from the village quarry and stop at its approved boundary.";
		else if (role == "guard")
			needs = "I watch for hostile creatures and help residents reach shelter.";
		else if (role == "builder")
			needs = "I work on approved village repairs and building projects.";
		else
			needs = "I am working as a " + role + ".";
		needs += " Current work: " + current_work + ".";
	}
	lua_pushlstring(L, greeting.data(), greeting.size());
	lua_pushlstring(L, needs.data(), needs.size());
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_set_request(lua_State *L)
{
	luaL_checkstack(L, 24, "native village request set stack");
	if (!lua_istable(L, 1) || !lua_isstring(L, 2) || !lua_isstring(L, 3) ||
			!lua_isstring(L, 4) || !lua_isnumber(L, 5))
		return luaL_error(L, "invalid native village request arguments");
	const int village_id = 2;
	const int actor = 3;
	const int item = 4;
	const int quantity = 5;
	const int reward = 6;
	auto reject = [&](const char *message) {
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	size_t actor_length = 0;
	const char *actor_text = lua_tolstring(L, actor, &actor_length);
	if (!actor_text || actor_length == 0 || actor_length > 64)
		return reject("invalid village request");
	size_t item_length = 0;
	const char *item_text = lua_tolstring(L, item, &item_length);
	if (item_length == 0 || item_length > 256)
		return reject("invalid village request");
	bool colon_seen = false;
	bool component_empty = true;
	for (std::size_t index = 0; index < item_length; ++index) {
		const unsigned char ch = item_text[index];
		if (ch == ':') {
			if (colon_seen || component_empty)
				return reject("invalid village request");
			colon_seen = true;
			component_empty = true;
		} else if (std::isalnum(ch) || ch == '_' || ch == '-') {
			component_empty = false;
		} else {
			return reject("invalid village request");
		}
	}
	if (!colon_seen || component_empty || lua_type(L, quantity) != LUA_TNUMBER)
		return reject("invalid village request");
	const lua_Number quantity_value = lua_tonumber(L, quantity);
	if (!std::isfinite(quantity_value) || std::floor(quantity_value) != quantity_value ||
			quantity_value < 1.0 || quantity_value > 999.0)
		return reject("invalid village request");
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1))
		return reject("village item registry is unavailable");
	lua_getfield(L, -1, "registered_items");
	lua_remove(L, -2);
	if (!lua_istable(L, -1))
		return reject("village item registry is unavailable");
	const int registered_items = absolute_index(L, -1);
	lua_pushvalue(L, item);
	lua_gettable(L, registered_items);
	const bool item_registered = lua_istable(L, -1);
	lua_pop(L, 1);
	if (!item_registered)
		return reject("invalid village request");
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1))
		return reject("invalid reward");
	if (lua_isnil(L, reward))
		lua_pushliteral(L, "");
	else
		lua_pushvalue(L, reward);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return reject("invalid reward");
	const int reward_stack = absolute_index(L, -1);
	lua_getfield(L, reward_stack, "is_empty");
	lua_pushvalue(L, reward_stack);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return reject("invalid reward");
	const bool empty_reward = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!empty_reward) {
		lua_getfield(L, reward_stack, "get_count");
		lua_pushvalue(L, reward_stack);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return reject("invalid reward");
		const lua_Integer count = lua_tointeger(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, reward_stack, "get_name");
		lua_pushvalue(L, reward_stack);
		if (lua_pcall(L, 1, 1, 0) != 0)
			return reject("invalid reward");
		lua_gettable(L, registered_items);
		const bool registered_reward = lua_istable(L, -1);
		lua_pop(L, 1);
		if (count < 1 || count > 99 || !registered_reward)
			return reject("invalid reward");
	}
	lua_getfield(L, reward_stack, "to_string");
	lua_pushvalue(L, reward_stack);
	if (lua_pcall(L, 1, 1, 0) != 0)
		return reject("invalid reward");
	const int reward_text = absolute_index(L, -1);
	lua_newtable(L);
	const int village_fields = absolute_index(L, -1);
	lua_pushliteral(L, "next_request");
	lua_rawseti(L, village_fields, 1);
	lua_pushliteral(L, "operations");
	lua_rawseti(L, village_fields, 2);
	lua_pushliteral(L, "request");
	lua_rawseti(L, village_fields, 3);
	if (!call_core(L, "native_village_store_fields", {village_id, village_fields}, 1) ||
			!lua_istable(L, -1))
		return reject("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "operations");
	bool delivery_pending = false;
	if (lua_istable(L, -1)) {
		const int operations = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, operations) != 0) {
			if (lua_istable(L, -1)) {
				const int operation = absolute_index(L, -1);
				const std::string phase = [&]() {
					lua_getfield(L, operation, "phase");
					const std::string value = lua_type(L, -1) == LUA_TSTRING
													  ? lua_tostring(L, -1)
													  : std::string();
					lua_pop(L, 1);
					return value;
				}();
				lua_getfield(L, operation, "kind");
				const bool is_delivery =
						lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "player_delivery";
				const bool no_kind = lua_isnil(L, -1);
				lua_pop(L, 1);
				lua_getfield(L, operation, "delivered");
				const bool has_delivered = lua_type(L, -1) == LUA_TSTRING;
				lua_pop(L, 1);
				lua_getfield(L, operation, "slot");
				const bool has_slot = lua_isnumber(L, -1);
				lua_pop(L, 1);
				if (phase == "prepared" &&
						(is_delivery || (no_kind && has_delivered && has_slot)))
					delivery_pending = true;
			}
			lua_pop(L, 1);
			if (delivery_pending) {
				lua_pop(L, 1);
				break;
			}
		}
	} else {
		lua_pop(L, 1);
	}
	if (delivery_pending)
		return reject("a player delivery is still pending recovery");
	lua_getfield(L, village, "next_request");
	const bool sequence_missing = lua_isnil(L, -1);
	const bool sequence_number = lua_type(L, -1) == LUA_TNUMBER;
	const lua_Number sequence = sequence_number ? lua_tonumber(L, -1) : 1.0;
	lua_pop(L, 1);
	if ((!sequence_missing && !sequence_number) || !std::isfinite(sequence) ||
			std::floor(sequence) != sequence || sequence < 1.0 ||
			sequence >= 2147483647.0)
		return reject("village request sequence exhausted");
	lua_newtable(L);
	const int request = absolute_index(L, -1);
	lua_pushnumber(L, sequence);
	lua_setfield(L, request, "version");
	lua_pushvalue(L, actor);
	lua_setfield(L, request, "actor");
	lua_pushvalue(L, item);
	lua_setfield(L, request, "item");
	lua_pushnumber(L, quantity_value);
	lua_setfield(L, request, "quantity");
	lua_pushinteger(L, 0);
	lua_setfield(L, request, "contributed");
	lua_pushvalue(L, reward_text);
	lua_setfield(L, request, "reward");
	lua_newtable(L);
	const int updates = absolute_index(L, -1);
	lua_pushvalue(L, request);
	lua_setfield(L, updates, "request");
	lua_pushnumber(L, sequence + 1.0);
	lua_setfield(L, updates, "next_request");
	if (!call_core(
				L, "native_village_store_set_village_fields", {village_id, updates}, 1))
		return lua_error(L);
	const bool saved = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!saved)
		return reject("could not save village request");
	lua_pushboolean(L, true);
	lua_pushnumber(L, sequence);
	return 2;
}

int ModApiFmVillagePlanning::l_native_village_clear_request(lua_State *L)
{
	luaL_checkstack(L, 16, "native village request clear stack");
	if (!lua_isstring(L, 1))
		return luaL_error(L, "invalid native village request clear arguments");
	const int village_id = 1;
	auto reject = [&](const char *message) {
		lua_pushboolean(L, false);
		lua_pushstring(L, message);
		return 2;
	};
	lua_newtable(L);
	const int fields = absolute_index(L, -1);
	for (int index = 1; index <= 2; ++index) {
		lua_pushstring(L, index == 1 ? "operations" : "request");
		lua_rawseti(L, fields, index);
	}
	if (!call_core(L, "native_village_store_fields", {village_id, fields}, 1) ||
			!lua_istable(L, -1))
		return reject("unknown village");
	const int village = absolute_index(L, -1);
	lua_getfield(L, village, "operations");
	bool delivery_pending = false;
	if (lua_istable(L, -1)) {
		const int operations = absolute_index(L, -1);
		lua_pushnil(L);
		while (lua_next(L, operations) != 0) {
			if (lua_istable(L, -1)) {
				const int operation = absolute_index(L, -1);
				lua_getfield(L, operation, "phase");
				const bool prepared = lua_type(L, -1) == LUA_TSTRING &&
									  std::string_view(lua_tostring(L, -1)) == "prepared";
				lua_pop(L, 1);
				lua_getfield(L, operation, "kind");
				const bool is_delivery =
						lua_type(L, -1) == LUA_TSTRING &&
						std::string_view(lua_tostring(L, -1)) == "player_delivery";
				const bool no_kind = lua_isnil(L, -1);
				lua_pop(L, 1);
				lua_getfield(L, operation, "delivered");
				const bool has_delivered = lua_type(L, -1) == LUA_TSTRING;
				lua_pop(L, 1);
				lua_getfield(L, operation, "slot");
				const bool has_slot = lua_isnumber(L, -1);
				lua_pop(L, 1);
				if (prepared && (is_delivery || (no_kind && has_delivered && has_slot)))
					delivery_pending = true;
			}
			lua_pop(L, 1);
			if (delivery_pending) {
				lua_pop(L, 1);
				break;
			}
		}
	} else {
		lua_pop(L, 1);
	}
	if (delivery_pending)
		return reject("a player delivery is still pending recovery");
	lua_getfield(L, village, "request");
	const bool has_request = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!has_request)
		return reject("no active village request");
	lua_newtable(L);
	lua_pushliteral(L, "request");
	lua_rawseti(L, -2, 1);
	if (!call_core(L, "native_village_store_clear_fields",
				{village_id, absolute_index(L, -1)}, 1))
		return lua_error(L);
	const bool cleared = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!cleared)
		return reject("could not save request removal");
	lua_pushboolean(L, true);
	return 1;
}
