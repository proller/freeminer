// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>

namespace
{
constexpr lua_Integer FM_STOCK_SLOT_LIMIT = 32;
constexpr lua_Integer FM_STOCK_JOB_LIMIT = 4096;

bool validSlot(lua_Number value)
{
	return std::isfinite(value) && value >= 1 && value <= FM_STOCK_SLOT_LIMIT &&
		   std::floor(value) == value;
}

void markSlot(lua_State *L, int locked, int hard, lua_Integer index, bool hard_lock)
{
	lua_pushboolean(L, true);
	lua_rawseti(L, locked, index);
	if (hard_lock) {
		lua_pushboolean(L, true);
		lua_rawseti(L, hard, index);
	}
}

void markFieldSlot(
		lua_State *L, int table, const char *name, int locked, int hard, bool hard_lock)
{
	lua_getfield(L, table, name);
	if (lua_isnumber(L, -1)) {
		const lua_Number value = lua_tonumber(L, -1);
		if (validSlot(value))
			markSlot(L, locked, hard, static_cast<lua_Integer>(value), hard_lock);
	}
	lua_pop(L, 1);
}

bool stringFieldEquals(lua_State *L, int table, const char *name, const char *value)
{
	lua_getfield(L, table, name);
	const bool matches =
			lua_type(L, -1) == LUA_TSTRING && std::string(lua_tostring(L, -1)) == value;
	lua_pop(L, 1);
	return matches;
}
} // namespace

int ModApiFmMob::l_native_village_stock_pending_slots(lua_State *L)
{
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && lua_type(L, 2) != LUA_TSTRING) ||
			(!lua_isnil(L, 3) && lua_type(L, 3) != LUA_TSTRING &&
					lua_type(L, 3) != LUA_TNUMBER)) {
		lua_newtable(L);
		lua_newtable(L);
		lua_newtable(L);
		return 3;
	}
	const int village = 1;
	lua_newtable(L);
	const int locked = lua_gettop(L);
	lua_newtable(L);
	const int sapling_counts = lua_gettop(L);
	lua_newtable(L);
	const int hard = lua_gettop(L);

	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents) != 0) {
			const bool excluded = !lua_isnil(L, 2) && lua_rawequal(L, -2, 2);
			if (!excluded && lua_istable(L, -1)) {
				const int resident = lua_gettop(L);
				lua_getfield(L, resident, "transfer");
				if (lua_istable(L, -1))
					markFieldSlot(L, lua_gettop(L), "index", locked, hard, true);
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, village, "jobs");
	if (lua_istable(L, -1)) {
		const int jobs = lua_gettop(L);
		const lua_Integer count = std::min<lua_Integer>(
				static_cast<lua_Integer>(lua_objlen(L, jobs)), FM_STOCK_JOB_LIMIT);
		for (lua_Integer index = 1; index <= count; ++index) {
			lua_rawgeti(L, jobs, index);
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int job = lua_gettop(L);
			lua_getfield(L, job, "kind");
			const bool process = lua_type(L, -1) == LUA_TSTRING &&
								 std::string(lua_tostring(L, -1)) == "process";
			lua_pop(L, 1);
			lua_getfield(L, job, "processing_phase");
			const bool processing = !lua_isnil(L, -1) && lua_toboolean(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, job, "processed");
			const bool processed = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (process && processing && !processed) {
				lua_getfield(L, job, "slots");
				if (lua_istable(L, -1)) {
					lua_pushnil(L);
					while (lua_next(L, -2) != 0) {
						if (lua_isnumber(L, -2)) {
							const lua_Number value = lua_tonumber(L, -2);
							if (validSlot(value))
								markSlot(L, locked, hard, static_cast<lua_Integer>(value),
										true);
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
				lua_getfield(L, job, "output_slot");
				if (lua_istable(L, -1))
					markFieldSlot(L, lua_gettop(L), "index", locked, hard, true);
				lua_pop(L, 1);
			}

			lua_getfield(L, job, "id");
			const bool excluded_job = !lua_isnil(L, 3) && lua_rawequal(L, -1, 3);
			lua_pop(L, 1);
			lua_getfield(L, job, "seed_before");
			const bool seed_before = !lua_isnil(L, -1) && lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (!excluded_job && !seed_before) {
				lua_getfield(L, job, "sapling_reservation");
				if (lua_istable(L, -1)) {
					const int reservation = lua_gettop(L);
					lua_getfield(L, reservation, "index");
					const bool has_index = lua_isnumber(L, -1);
					const lua_Number index_value = lua_tonumber(L, -1);
					lua_pop(L, 1);
					lua_getfield(L, reservation, "name");
					const bool has_name = lua_type(L, -1) == LUA_TSTRING;
					lua_pop(L, 1);
					lua_getfield(L, reservation, "count");
					const bool has_count = lua_isnumber(L, -1);
					const lua_Number count_value = lua_tonumber(L, -1);
					lua_pop(L, 1);
					if (has_index && has_name && has_count && validSlot(index_value) &&
							std::isfinite(count_value) && count_value >= 1.0) {
						const lua_Integer slot = static_cast<lua_Integer>(index_value);
						lua_pushboolean(L, true);
						lua_rawseti(L, locked, slot);
						lua_rawgeti(L, sapling_counts, slot);
						const lua_Number existing = lua_tonumber(L, -1);
						lua_pop(L, 1);
						lua_pushnumber(L, existing + count_value);
						lua_rawseti(L, sapling_counts, slot);
					}
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_getfield(L, village, "operations");
	if (lua_istable(L, -1)) {
		const int operations = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, operations) != 0) {
			if (lua_istable(L, -1)) {
				const int operation = lua_gettop(L);
				const bool prepared =
						stringFieldEquals(L, operation, "phase", "prepared");
				const bool modern =
						stringFieldEquals(L, operation, "kind", "shop_purchase") ||
						stringFieldEquals(L, operation, "kind", "shop_sale") ||
						stringFieldEquals(L, operation, "kind", "player_delivery");
				bool legacy = false;
				if (!modern) {
					lua_getfield(L, operation, "kind");
					const bool no_kind = lua_isnil(L, -1);
					lua_pop(L, 1);
					lua_getfield(L, operation, "delivered");
					const bool has_delivered = lua_type(L, -1) == LUA_TSTRING;
					lua_pop(L, 1);
					lua_getfield(L, operation, "slot");
					const bool has_slot = lua_isnumber(L, -1);
					lua_pop(L, 1);
					legacy = no_kind && has_delivered && has_slot;
				}
				if (prepared && (modern || legacy)) {
					lua_getfield(L, operation, "stock_changes");
					if (lua_istable(L, -1)) {
						lua_pushnil(L);
						while (lua_next(L, -2) != 0) {
							if (lua_isnumber(L, -2)) {
								const lua_Number value = lua_tonumber(L, -2);
								if (validSlot(value))
									markSlot(L, locked, hard,
											static_cast<lua_Integer>(value), true);
							}
							lua_pop(L, 1);
						}
					} else {
						lua_pop(L, 1);
						markFieldSlot(L, operation, "slot", locked, hard, true);
						markFieldSlot(L, operation, "reward_slot", locked, hard, true);
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_pushvalue(L, locked);
	lua_pushvalue(L, sapling_counts);
	lua_pushvalue(L, hard);
	return 3;
}

namespace
{
bool parseItemString(
		const char *text, std::size_t length, std::string &name, lua_Integer &count)
{
	if (!text || length == 0)
		return false;
	std::size_t split = length;
	for (std::size_t i = 0; i < length; ++i) {
		if (text[i] == ' ') {
			split = i;
			break;
		}
	}
	if (split == 0)
		return false;
	name.assign(text, split);
	count = 1;
	if (split == length)
		return true;
	const std::string count_text(text + split + 1, length - split - 1);
	char *end = nullptr;
	const long parsed = std::strtol(count_text.c_str(), &end, 10);
	if (!end || *end != '\0' || parsed <= 0 || parsed > 65535)
		return false;
	count = parsed;
	return true;
}

bool mealValue(lua_State *L, int meal_values, const std::string &name, lua_Integer &value)
{
	lua_getfield(L, meal_values, name.c_str());
	const bool valid = lua_isnumber(L, -1);
	const lua_Number number = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!valid || !std::isfinite(number) || number < 0 || number > 1000)
		return false;
	value = static_cast<lua_Integer>(number);
	return true;
}

bool transferTouchesFood(lua_State *L, int transfer, int meal_values, bool &known)
{
	known = false;
	lua_getfield(L, transfer, "kind");
	const char *kind = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	if (std::string(kind) == "meal") {
		lua_pop(L, 1);
		known = true;
		return true;
	}
	if (std::string(kind) == "wield" || std::string(kind) == "dropped") {
		lua_pop(L, 1);
		known = true;
		return false;
	}
	lua_pop(L, 1);
	bool inspected = false;
	const char *fields[] = {"before", "after", "carried_before", "carried_after"};
	for (const char *field : fields) {
		lua_getfield(L, transfer, field);
		if (lua_type(L, -1) == LUA_TSTRING) {
			inspected = true;
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			if (length > 0) {
				std::string name;
				lua_Integer count = 1;
				if (!parseItemString(text, length, name, count)) {
					lua_pop(L, 1);
					known = false;
					return false;
				}
				lua_Integer value = 0;
				if (mealValue(L, meal_values, name, value) && value > 0) {
					lua_pop(L, 1);
					known = true;
					return true;
				}
			}
		}
		lua_pop(L, 1);
	}
	known = inspected;
	return false;
}
} // namespace

int ModApiFmMob::l_native_village_food_reserve(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_isnumber(L, 6)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number per_resident_number = lua_tonumber(L, 6);
	if (!std::isfinite(per_resident_number) || per_resident_number < 1 ||
			per_resident_number > 1000 ||
			std::floor(per_resident_number) != per_resident_number) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer per_resident = static_cast<lua_Integer>(per_resident_number);
	const int base = lua_gettop(L);

	lua_newtable(L);
	const int locked = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, 4) != 0) {
		if (lua_isnumber(L, -2)) {
			const lua_Number index = lua_tonumber(L, -2);
			if (validSlot(index)) {
				lua_pushboolean(L, true);
				lua_rawseti(L, locked, static_cast<lua_Integer>(index));
			}
		}
		lua_pop(L, 1);
	}

	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "slots");
			if (lua_istable(L, -1)) {
				lua_pushnil(L);
				while (lua_next(L, -2) != 0) {
					if (lua_isnumber(L, -2)) {
						const lua_Number index = lua_tonumber(L, -2);
						if (validSlot(index)) {
							lua_pushboolean(L, true);
							lua_rawseti(L, locked, static_cast<lua_Integer>(index));
						}
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}

	lua_Integer residents = 0;
	lua_Integer pending_transfers = 0;
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		if (lua_istable(L, -1)) {
			const int resident = lua_gettop(L);
			++residents;
			lua_getfield(L, resident, "transfer");
			if (lua_istable(L, -1)) {
				const int transfer = lua_gettop(L);
				bool known = false;
				const bool touches = transferTouchesFood(L, transfer, 5, known);
				if (!known || touches)
					++pending_transfers;
				lua_getfield(L, transfer, "index");
				if (lua_isnumber(L, -1)) {
					const lua_Number index = lua_tonumber(L, -1);
					if (validSlot(index)) {
						lua_pushboolean(L, true);
						lua_rawseti(L, locked, static_cast<lua_Integer>(index));
					}
				}
				lua_pop(L, 1);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}

	lua_Integer meals = 0;
	const lua_Integer stack_count = static_cast<lua_Integer>(lua_objlen(L, 1));
	for (lua_Integer index = 1; index <= stack_count; ++index) {
		lua_rawgeti(L, locked, index);
		const bool is_locked = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (is_locked)
			continue;
		lua_rawgeti(L, 1, index);
		if (lua_type(L, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(L, -1, &length);
			std::string name;
			lua_Integer count = 0;
			if (parseItemString(text, length, name, count)) {
				lua_Integer value = 0;
				if (mealValue(L, 5, name, value) && value > 0)
					meals += count * value;
			}
		}
		lua_pop(L, 1);
	}
	lua_settop(L, base);

	lua_createtable(L, 0, 5);
	const int result = lua_gettop(L);
	lua_pushinteger(L, meals);
	lua_setfield(L, result, "meals");
	lua_pushinteger(L, residents);
	lua_setfield(L, result, "residents");
	const auto maximum = std::numeric_limits<lua_Integer>::max();
	const lua_Integer daily_budget =
			residents > maximum / per_resident ? maximum : residents * per_resident;
	lua_pushinteger(L, daily_budget);
	lua_setfield(L, result, "daily_budget");
	lua_pushinteger(L, pending_transfers);
	lua_setfield(L, result, "pending_transfers");
	lua_pushboolean(L, pending_transfers == 0);
	lua_setfield(L, result, "reliable");
	return 1;
}

namespace
{
void addMap(lua_State *L, int table, const std::string &name, lua_Integer value)
{
	lua_getfield(L, table, name.c_str());
	const lua_Integer current = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	lua_pushinteger(L, current + value);
	lua_setfield(L, table, name.c_str());
}

bool stackName(lua_State *L, int index, std::string &name, lua_Integer &count)
{
	if (lua_type(L, index) != LUA_TSTRING)
		return false;
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return parseItemString(text, length, name, count);
}

bool markPending(lua_State *L, int pending, int seen, int index)
{
	std::string name;
	lua_Integer count = 0;
	if (!stackName(L, index, name, count))
		return false;
	lua_getfield(L, seen, name.c_str());
	const bool already = lua_toboolean(L, -1);
	lua_pop(L, 1);
	if (already)
		return true;
	lua_pushboolean(L, true);
	lua_setfield(L, seen, name.c_str());
	addMap(L, pending, name, 1);
	return true;
}
} // namespace

int ModApiFmMob::l_native_village_stock_inputs(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const int village = 1;
	const int stacks = 2;
	const int reservations = 3;
	const int locked_slots = 4;
	const int base = lua_gettop(L);

	lua_newtable(L);
	const int counts = lua_gettop(L);
	lua_newtable(L);
	const int locked = lua_gettop(L);
	lua_newtable(L);
	const int reserved = lua_gettop(L);
	lua_newtable(L);
	const int carried = lua_gettop(L);
	lua_newtable(L);
	const int pending = lua_gettop(L);
	lua_newtable(L);
	const int locked_indices = lua_gettop(L);

	const lua_Integer stack_count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, stacks)), FM_STOCK_JOB_LIMIT);
	for (lua_Integer index = 1; index <= stack_count; ++index) {
		lua_rawgeti(L, stacks, index);
		std::string name;
		lua_Integer count = 0;
		if (stackName(L, -1, name, count))
			addMap(L, counts, name, count);
		lua_pop(L, 1);
	}

	lua_pushnil(L);
	while (lua_next(L, locked_slots) != 0) {
		if (lua_isnumber(L, -2)) {
			const lua_Number index = lua_tonumber(L, -2);
			if (validSlot(index)) {
				lua_pushboolean(L, true);
				lua_rawseti(L, locked_indices, static_cast<lua_Integer>(index));
			}
		}
		lua_pop(L, 1);
	}

	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "slots");
			if (lua_istable(L, -1)) {
				const int slots = lua_gettop(L);
				lua_pushnil(L);
				while (lua_next(L, slots) != 0) {
					if (lua_istable(L, -1)) {
						const int slot = lua_gettop(L);
						if (lua_isnumber(L, -2)) {
							const lua_Number index = lua_tonumber(L, -2);
							if (validSlot(index)) {
								lua_pushboolean(L, true);
								lua_rawseti(L, locked_indices,
										static_cast<lua_Integer>(index));
							}
						}
						lua_getfield(L, slot, "name");
						std::string name;
						if (lua_type(L, -1) == LUA_TSTRING) {
							std::size_t length = 0;
							const char *text = lua_tolstring(L, -1, &length);
							name.assign(text, length);
						}
						lua_pop(L, 1);
						lua_getfield(L, slot, "count");
						const lua_Number count = lua_tonumber(L, -1);
						const bool valid_count =
								lua_isnumber(L, -1) && std::isfinite(count) && count >= 1;
						lua_pop(L, 1);
						if (!name.empty() && valid_count)
							addMap(L, reserved, name, static_cast<lua_Integer>(count));
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}

	lua_pushnil(L);
	while (lua_next(L, locked_indices) != 0) {
		if (lua_isnumber(L, -2)) {
			const lua_Integer index = lua_tointeger(L, -2);
			lua_rawgeti(L, stacks, index);
			std::string name;
			lua_Integer count = 0;
			if (stackName(L, -1, name, count))
				addMap(L, locked, name, count);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}

	lua_Integer residents = 0;
	lua_Integer pending_transfers = 0;
	lua_Integer unknown_pending = 0;
	lua_getfield(L, village, "residents");
	if (lua_istable(L, -1)) {
		const int residents_table = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, residents_table) != 0) {
			if (lua_istable(L, -1)) {
				const int resident = lua_gettop(L);
				++residents;
				lua_getfield(L, resident, "inventory");
				if (lua_istable(L, -1)) {
					const lua_Integer inventory_count = std::min<lua_Integer>(
							static_cast<lua_Integer>(lua_objlen(L, -1)),
							FM_STOCK_JOB_LIMIT);
					for (lua_Integer index = 1; index <= inventory_count; ++index) {
						lua_rawgeti(L, -1, index);
						std::string name;
						lua_Integer count = 0;
						if (stackName(L, -1, name, count))
							addMap(L, carried, name, count);
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
				lua_getfield(L, resident, "transfer");
				if (lua_istable(L, -1)) {
					const int transfer = lua_gettop(L);
					++pending_transfers;
					lua_getfield(L, transfer, "kind");
					const std::string kind =
							lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
					lua_pop(L, 1);
					bool saw = false;
					if (kind != "wield") {
						lua_newtable(L);
						const int seen = lua_gettop(L);
						lua_getfield(L, transfer, "carried_before");
						saw = markPending(L, pending, seen, -1) || saw;
						lua_pop(L, 1);
						lua_getfield(L, transfer, "carried_after");
						saw = markPending(L, pending, seen, -1) || saw;
						lua_pop(L, 1);
						if (kind == "meal") {
							lua_getfield(L, transfer, "before");
							saw = markPending(L, pending, seen, -1) || saw;
							lua_pop(L, 1);
							lua_getfield(L, transfer, "after");
							saw = markPending(L, pending, seen, -1) || saw;
							lua_pop(L, 1);
						}
						lua_pop(L, 1);
					}
					if (!saw && kind != "wield")
						++unknown_pending;
					lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
					lua_getfield(L, resident, "carried");
					std::string name;
					lua_Integer count = 0;
					if (stackName(L, -1, name, count))
						addMap(L, carried, name, count);
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_createtable(L, 0, 8);
	const int result = lua_gettop(L);
	lua_pushvalue(L, counts);
	lua_setfield(L, result, "counts");
	lua_pushvalue(L, locked);
	lua_setfield(L, result, "locked");
	lua_pushvalue(L, reserved);
	lua_setfield(L, result, "reserved");
	lua_pushvalue(L, carried);
	lua_setfield(L, result, "carried");
	lua_pushvalue(L, pending);
	lua_setfield(L, result, "pending_by_item");
	lua_pushinteger(L, residents);
	lua_setfield(L, result, "residents");
	lua_pushinteger(L, pending_transfers);
	lua_setfield(L, result, "pending_transfer_count");
	lua_pushinteger(L, unknown_pending);
	lua_setfield(L, result, "unknown_pending_count");
	return 1;
}

namespace
{
double mapNumber(lua_State *L, int table, const std::string &name)
{
	lua_getfield(L, table, name.c_str());
	const double value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return std::isfinite(value) ? value : 0.0;
}

void raiseTarget(
		std::map<std::string, double> &desired, const std::string &name, double value)
{
	if (!std::isfinite(value) || value <= 0)
		return;
	auto found = desired.find(name);
	if (found == desired.end())
		desired[name] = value;
	else
		found->second = std::max(found->second, value);
}

void addTarget(
		std::map<std::string, double> &desired, const std::string &name, double value)
{
	if (!std::isfinite(value) || value <= 0)
		return;
	desired[name] += value;
}
} // namespace

int ModApiFmMob::l_native_village_stock_shortages(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) ||
			(!lua_isnil(L, 3) && !lua_istable(L, 3)) ||
			(!lua_isnil(L, 4) && !lua_istable(L, 4))) {
		lua_pushnil(L);
		return 1;
	}
	const int village = 1;
	const int inputs = 2;
	const int max_targets = 3;
	const int add_targets = 4;
	const int base = lua_gettop(L);

	lua_getfield(L, inputs, "counts");
	const int counts = lua_istable(L, -1) ? lua_gettop(L) : 0;
	if (!counts)
		lua_newtable(L);
	const int counts_table = counts ? counts : lua_gettop(L);
	lua_getfield(L, inputs, "locked");
	const int locked = lua_istable(L, -1) ? lua_gettop(L) : 0;
	if (!locked)
		lua_newtable(L);
	const int locked_table = locked ? locked : lua_gettop(L);
	lua_getfield(L, inputs, "reserved");
	const int reserved = lua_istable(L, -1) ? lua_gettop(L) : 0;
	if (!reserved)
		lua_newtable(L);
	const int reserved_table = reserved ? reserved : lua_gettop(L);
	lua_getfield(L, inputs, "carried");
	const int carried = lua_istable(L, -1) ? lua_gettop(L) : 0;
	if (!carried)
		lua_newtable(L);
	const int carried_table = carried ? carried : lua_gettop(L);
	lua_getfield(L, inputs, "pending_by_item");
	const int pending = lua_istable(L, -1) ? lua_gettop(L) : 0;
	if (!pending)
		lua_newtable(L);
	const int pending_table = pending ? pending : lua_gettop(L);
	lua_getfield(L, inputs, "residents");
	double residents = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, inputs, "unknown_pending_count");
	double unknown_pending = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, inputs, "pending_transfer_count");
	double pending_transfer_count = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!std::isfinite(residents) || residents < 0)
		residents = 0;
	if (!std::isfinite(unknown_pending) || unknown_pending < 0)
		unknown_pending = 0;
	if (!std::isfinite(pending_transfer_count) || pending_transfer_count < 0)
		pending_transfer_count = 0;

	std::map<std::string, double> desired;
	lua_getfield(L, village, "stock_targets");
	if (lua_istable(L, -1)) {
		lua_pushnil(L);
		while (lua_next(L, -2) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
				const int target = lua_gettop(L);
				lua_getfield(L, target, "base");
				const double base_amount = lua_tonumber(L, -1);
				lua_pop(L, 1);
				lua_getfield(L, target, "per_resident");
				const double per_resident = lua_tonumber(L, -1);
				lua_pop(L, 1);
				if (std::isfinite(base_amount) && std::isfinite(per_resident)) {
					std::size_t length = 0;
					const char *name = lua_tolstring(L, -2, &length);
					raiseTarget(desired, std::string(name, length),
							base_amount + per_resident * residents);
				}
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	if (lua_istable(L, max_targets)) {
		lua_pushnil(L);
		while (lua_next(L, max_targets) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *name = lua_tolstring(L, -2, &length);
				raiseTarget(desired, std::string(name, length), lua_tonumber(L, -1));
			}
			lua_pop(L, 1);
		}
	}
	if (lua_istable(L, add_targets)) {
		lua_pushnil(L);
		while (lua_next(L, add_targets) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *name = lua_tolstring(L, -2, &length);
				addTarget(desired, std::string(name, length), lua_tonumber(L, -1));
			}
			lua_pop(L, 1);
		}
	}
	lua_getfield(L, village, "job_stock_targets");
	if (lua_istable(L, -1)) {
		lua_pushnil(L);
		while (lua_next(L, -2) != 0) {
			if (lua_type(L, -2) == LUA_TSTRING) {
				std::size_t length = 0;
				const char *name = lua_tolstring(L, -2, &length);
				addTarget(desired, std::string(name, length), lua_tonumber(L, -1));
			}
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);

	lua_createtable(L, static_cast<int>(desired.size()), 0);
	int result_index = 1;
	for (const auto &entry : desired) {
		const double count = mapNumber(L, counts_table, entry.first);
		const double locked_count = mapNumber(L, locked_table, entry.first);
		const double reserved_count = mapNumber(L, reserved_table, entry.first);
		const double carried_count = mapNumber(L, carried_table, entry.first);
		const double pending_count = mapNumber(L, pending_table, entry.first);
		const double available = count - locked_count;
		const double unmet = std::max(0.0, entry.second - count - carried_count);
		const double shortage = std::max(0.0, entry.second - available);
		lua_createtable(L, 0, 10);
		const int item = lua_gettop(L);
		lua_pushlstring(L, entry.first.data(), entry.first.size());
		lua_setfield(L, item, "name");
		lua_pushnumber(L, entry.second);
		lua_setfield(L, item, "desired");
		lua_pushnumber(L, available);
		lua_setfield(L, item, "available");
		lua_pushnumber(L, carried_count);
		lua_setfield(L, item, "carried");
		lua_pushnumber(L, pending_count + unknown_pending);
		lua_setfield(L, item, "pending_transfers");
		lua_pushnumber(L, pending_transfer_count);
		lua_setfield(L, item, "pending_transfer_count");
		lua_pushnumber(L, reserved_count);
		lua_setfield(L, item, "reserved");
		lua_pushnumber(L, locked_count);
		lua_setfield(L, item, "locked");
		lua_pushnumber(L, shortage);
		lua_setfield(L, item, "shortage");
		lua_pushnumber(L, unmet);
		lua_setfield(L, item, "unmet");
		lua_rawseti(L, -2, result_index++);
	}
	return 1;
}

namespace
{
bool pushCoreFunction(lua_State *L, const char *name)
{
	if (!lua_checkstack(L, 4))
		return false;
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, -1, name);
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	return true;
}
} // namespace

int ModApiFmMob::l_native_village_apply_stow_plan(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3) ||
			!lua_isboolean(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number size_number = lua_tonumber(L, 3);
	if (!std::isfinite(size_number) || size_number < 1 || size_number > 128 ||
			std::floor(size_number) != size_number) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Integer size = static_cast<lua_Integer>(size_number);
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_resident_inventory_stow_plan")) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	lua_pushvalue(L, 4);
	if (lua_pcall(L, 4, 1, 0) != 0) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int plan = lua_gettop(L);
	const lua_Integer plan_count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, plan)), size);

	lua_newtable(L);
	const int inventory = lua_gettop(L);
	const lua_Integer inventory_count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 1)), size);
	for (lua_Integer index = 1; index <= inventory_count; ++index) {
		lua_rawgeti(L, 1, index);
		lua_rawseti(L, inventory, index);
	}
	for (lua_Integer index = 1; index <= plan_count; ++index) {
		lua_rawgeti(L, plan, index);
		if (!lua_istable(L, -1)) {
			lua_settop(L, base);
			lua_pushnil(L);
			return 1;
		}
		const int change = lua_gettop(L);
		lua_getfield(L, change, "index");
		const bool has_index = lua_isnumber(L, -1);
		const lua_Number slot_value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, change, "stack");
		const bool has_stack = lua_type(L, -1) == LUA_TSTRING;
		if (!has_index || !has_stack || !validSlot(slot_value)) {
			lua_settop(L, base);
			lua_pushnil(L);
			return 1;
		}
		lua_pushvalue(L, -1);
		lua_rawseti(L, inventory, static_cast<lua_Integer>(slot_value));
		lua_pop(L, 2);
	}
	lua_pushvalue(L, inventory);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	return 1;
}

int ModApiFmMob::l_native_village_apply_take_plan(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number count_number = lua_tonumber(L, 3);
	if (!std::isfinite(count_number) || count_number < 1 || count_number > 65535 ||
			std::floor(count_number) != count_number) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	if (!pushCoreFunction(L, "native_mob_resident_inventory_take_plan")) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 3);
	if (lua_pcall(L, 3, 1, 0) != 0) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	const int plan = lua_gettop(L);
	lua_getfield(L, plan, "index");
	const bool has_index = lua_isnumber(L, -1);
	const lua_Number slot_value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, plan, "remaining");
	const bool has_remaining = lua_type(L, -1) == LUA_TSTRING;
	const int remaining = lua_gettop(L);
	lua_getfield(L, plan, "taken");
	const bool has_taken = lua_type(L, -1) == LUA_TSTRING;
	const int taken = lua_gettop(L);
	if (!has_index || !has_remaining || !has_taken || !validSlot(slot_value)) {
		lua_settop(L, base);
		lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	const int inventory = lua_gettop(L);
	const lua_Integer inventory_count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_STOCK_JOB_LIMIT);
	for (lua_Integer index = 1; index <= inventory_count; ++index) {
		lua_rawgeti(L, 1, index);
		lua_rawseti(L, inventory, index);
	}
	lua_pushvalue(L, remaining);
	lua_rawseti(L, inventory, static_cast<lua_Integer>(slot_value));
	lua_createtable(L, 0, 2);
	const int result = lua_gettop(L);
	lua_pushvalue(L, inventory);
	lua_setfield(L, result, "inventory");
	lua_pushvalue(L, taken);
	lua_setfield(L, result, "taken");
	return 1;
}

int ModApiFmMob::l_native_village_select_reservation_slots(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4)) {
		lua_pushnil(L);
		return 1;
	}
	const int base = lua_gettop(L);
	lua_newtable(L);
	const int used = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, 4) != 0) {
		if (lua_isnumber(L, -2)) {
			const lua_Number index = lua_tonumber(L, -2);
			if (validSlot(index)) {
				lua_pushboolean(L, true);
				lua_rawseti(L, used, static_cast<lua_Integer>(index));
			}
		}
		lua_pop(L, 1);
	}
	lua_newtable(L);
	const int selected = lua_gettop(L);
	const lua_Integer stack_count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_STOCK_SLOT_LIMIT);
	const lua_Integer name_count =
			std::min<lua_Integer>(static_cast<lua_Integer>(lua_objlen(L, 2)), 32);
	for (lua_Integer name_index = 1; name_index <= name_count; ++name_index) {
		lua_rawgeti(L, 2, name_index);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			continue;
		}
		std::size_t name_length = 0;
		const char *name_text = lua_tolstring(L, -1, &name_length);
		const std::string name(name_text, name_length);
		lua_getfield(L, 3, name.c_str());
		lua_Number remaining = lua_tonumber(L, -1);
		const bool has_remaining = lua_isnumber(L, -1);
		lua_pop(L, 1);
		lua_pop(L, 1);
		if (!has_remaining || !std::isfinite(remaining) || remaining <= 0)
			continue;
		for (lua_Integer index = 1; index <= stack_count; ++index) {
			lua_rawgeti(L, used, index);
			const bool is_used = lua_toboolean(L, -1);
			lua_pop(L, 1);
			if (is_used)
				continue;
			lua_rawgeti(L, 1, index);
			std::string stack_name;
			lua_Integer stack_count_value = 0;
			const bool has_stack = stackName(L, -1, stack_name, stack_count_value);
			if (has_stack && stack_name == name) {
				const lua_Integer amount = static_cast<lua_Integer>(
						std::min<lua_Number>(remaining, stack_count_value));
				lua_newtable(L);
				const int entry = lua_gettop(L);
				lua_pushvalue(L, -2);
				lua_setfield(L, entry, "stack");
				lua_pushlstring(L, name.data(), name.size());
				lua_setfield(L, entry, "name");
				lua_pushinteger(L, amount);
				lua_setfield(L, entry, "count");
				lua_pushinteger(L, stack_count_value);
				lua_setfield(L, entry, "locked");
				lua_rawseti(L, selected, index);
				lua_pushboolean(L, true);
				lua_rawseti(L, used, index);
				remaining -= amount;
			}
			lua_pop(L, 1);
			if (remaining <= 0)
				break;
		}
		if (!std::isfinite(remaining) || remaining > 0) {
			lua_settop(L, base);
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_pushvalue(L, selected);
	lua_replace(L, base + 1);
	lua_settop(L, base + 1);
	return 1;
}

namespace
{
void markReservationSlots(lua_State *L, int reservations, int locked, int hard)
{
	lua_pushnil(L);
	while (lua_next(L, reservations) != 0) {
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "slots");
			if (lua_istable(L, -1)) {
				const int slots = lua_gettop(L);
				lua_pushnil(L);
				while (lua_next(L, slots) != 0) {
					if (lua_isnumber(L, -2)) {
						const lua_Number index = lua_tonumber(L, -2);
						if (validSlot(index)) {
							lua_pushboolean(L, true);
							lua_rawseti(L, locked, static_cast<lua_Integer>(index));
							lua_pushboolean(L, true);
							lua_rawseti(L, hard, static_cast<lua_Integer>(index));
						}
					}
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
}

lua_Number tableSlotNumber(lua_State *L, int table, lua_Integer index)
{
	lua_pushinteger(L, index);
	lua_gettable(L, table);
	const lua_Number value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	return std::isfinite(value) ? value : 0.0;
}
} // namespace

int ModApiFmMob::l_native_village_validate_sapling_reservation(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 3) ||
			!lua_istable(L, 4)) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid sapling reservation");
		return 2;
	}
	lua_getfield(L, 2, "index");
	const bool has_index = lua_isnumber(L, -1);
	const lua_Number index_value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "name");
	const bool has_name = lua_type(L, -1) == LUA_TSTRING;
	const int name = lua_gettop(L);
	lua_getfield(L, 2, "count");
	const bool has_count = lua_isnumber(L, -1);
	const lua_Number count_value = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (!has_index || !has_name || !has_count || !validSlot(index_value) ||
			!std::isfinite(count_value) || count_value < 1) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "invalid sapling reservation");
		return 2;
	}
	const lua_Integer slot = static_cast<lua_Integer>(index_value);
	lua_newtable(L);
	const int locked = lua_gettop(L);
	lua_newtable(L);
	const int hard = lua_gettop(L);
	markReservationSlots(L, 4, locked, hard);
	lua_rawgeti(L, 1, slot);
	std::string stack_name;
	lua_Integer stack_count = 0;
	const bool has_stack = stackName(L, -1, stack_name, stack_count);
	lua_pop(L, 1);
	lua_rawgeti(L, hard, slot);
	const bool hard_locked = lua_toboolean(L, -1);
	lua_pop(L, 1);
	const lua_Number other = tableSlotNumber(L, 3, slot);
	const std::string saved_name = lua_tostring(L, name);
	const bool valid = has_stack && !hard_locked && stack_name == saved_name &&
					   static_cast<lua_Number>(stack_count) - other >= count_value;
	lua_settop(L, 0);
	lua_pushboolean(L, valid);
	if (valid)
		lua_pushnil(L);
	else
		lua_pushliteral(L, "reserved sapling stock changed");
	return 2;
}

int ModApiFmMob::l_native_village_find_unreserved_slot(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_istable(L, 3) ||
			!lua_istable(L, 4) || !lua_istable(L, 5) || !lua_istable(L, 6)) {
		lua_pushnil(L);
		lua_pushliteral(L, "no unreserved item");
		return 2;
	}
	const int name_index = 2;
	lua_newtable(L);
	const int locked = lua_gettop(L);
	lua_newtable(L);
	const int hard = lua_gettop(L);
	lua_pushnil(L);
	while (lua_next(L, 3) != 0) {
		if (lua_isnumber(L, -2)) {
			const lua_Number index = lua_tonumber(L, -2);
			if (validSlot(index)) {
				lua_pushboolean(L, true);
				lua_rawseti(L, locked, static_cast<lua_Integer>(index));
			}
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	while (lua_next(L, 5) != 0) {
		if (lua_isnumber(L, -2)) {
			const lua_Number index = lua_tonumber(L, -2);
			if (validSlot(index)) {
				lua_pushboolean(L, true);
				lua_rawseti(L, hard, static_cast<lua_Integer>(index));
			}
		}
		lua_pop(L, 1);
	}
	markReservationSlots(L, 6, locked, hard);
	std::size_t species_length = 0;
	const char *species = lua_tolstring(L, name_index, &species_length);
	const std::string name(species, species_length);
	const lua_Integer stack_count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_STOCK_SLOT_LIMIT);
	for (lua_Integer index = 1; index <= stack_count; ++index) {
		lua_rawgeti(L, 1, index);
		const int original = lua_gettop(L);
		std::string stack_name;
		lua_Integer count = 0;
		const bool has_stack = stackName(L, -1, stack_name, count);
		lua_rawgeti(L, locked, index);
		const bool is_locked = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_rawgeti(L, hard, index);
		const bool is_hard = lua_toboolean(L, -1);
		lua_pop(L, 1);
		const lua_Number saplings = tableSlotNumber(L, 4, index);
		if (has_stack && stack_name == name &&
				static_cast<lua_Number>(count) > saplings &&
				(!is_locked || saplings > 0) && !is_hard) {
			std::size_t original_length = 0;
			const char *original_text = lua_tolstring(L, original, &original_length);
			const std::string original_stack(original_text, original_length);
			lua_settop(L, 0);
			lua_pushinteger(L, index);
			lua_pushlstring(L, original_stack.data(), original_stack.size());
			return 2;
		}
		lua_pop(L, 1);
	}
	lua_settop(L, 0);
	lua_pushnil(L);
	lua_pushliteral(L, "no unreserved item");
	return 2;
}

int ModApiFmMob::l_native_village_stockpile_target_in_range(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const char *axes[] = {"x", "y", "z"};
	double values[2][3] = {};
	for (int table = 0; table < 2; ++table) {
		for (int axis = 0; axis < 3; ++axis) {
			lua_getfield(L, table + 1, axes[axis]);
			const bool valid = lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1));
			if (valid)
				values[table][axis] = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!valid) {
				lua_pushboolean(L, false);
				return 1;
			}
		}
	}
	const double dx = values[1][0] - values[0][0];
	const double dy = values[1][1] - values[0][1];
	const double dz = values[1][2] - values[0][2];
	lua_pushboolean(L, dx * dx + dy * dy + dz * dz <= 2.5 * 2.5);
	return 1;
}

int ModApiFmMob::l_native_village_unmet_stock_count(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	auto nonnegative = [](lua_Number value) {
		if (!std::isfinite(value) || value < 0)
			return 0.0;
		return static_cast<double>(value);
	};
	lua_getfield(L, 1, "unmet");
	const bool has_unmet = lua_isnumber(L, -1);
	const lua_Number unmet = lua_tonumber(L, -1);
	lua_pop(L, 1);
	if (has_unmet && std::isfinite(unmet) && unmet >= 0) {
		lua_pushnumber(L, unmet);
		return 1;
	}
	lua_getfield(L, 1, "locked");
	const bool has_locked = lua_isnumber(L, -1);
	const lua_Number locked = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "reserved");
	const lua_Number reserved = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "shortage");
	const lua_Number shortage = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "carried");
	const lua_Number carried = lua_tonumber(L, -1);
	lua_pop(L, 1);
	const double lock_value = has_locked && std::isfinite(locked) && locked >= 0
									  ? locked
									  : nonnegative(reserved);
	const double result =
			std::max(0.0, nonnegative(shortage) - lock_value - nonnegative(carried));
	lua_pushnumber(L, result);
	return 1;
}

int ModApiFmMob::l_native_village_resident_carry(lua_State *L)
{
	if (!lua_istable(L, 1) ||
			(lua_type(L, 2) != LUA_TSTRING && lua_type(L, 2) != LUA_TNUMBER)) {
		lua_pushnil(L);
		return 1;
	}
	lua_getfield(L, 1, "residents");
	if (!lua_istable(L, -1)) {
		lua_settop(L, 0);
		lua_pushnil(L);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_gettable(L, -2);
	if (!lua_istable(L, -1)) {
		lua_settop(L, 0);
		lua_pushnil(L);
		return 1;
	}
	const int resident = lua_gettop(L);
	lua_createtable(L, 0, 2);
	const int result = lua_gettop(L);
	lua_getfield(L, resident, "carried");
	if (lua_type(L, -1) == LUA_TSTRING)
		lua_setfield(L, result, "stack");
	else {
		lua_pop(L, 1);
		lua_pushliteral(L, "");
		lua_setfield(L, result, "stack");
	}
	lua_getfield(L, resident, "transfer");
	if (lua_istable(L, -1)) {
		const int source = lua_gettop(L);
		lua_newtable(L);
		const int transfer = lua_gettop(L);
		lua_pushnil(L);
		while (lua_next(L, source) != 0) {
			lua_pushvalue(L, -2);
			lua_insert(L, -2);
			lua_settable(L, transfer);
		}
		lua_setfield(L, result, "transfer");
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_pushvalue(L, result);
	lua_replace(L, 1);
	lua_settop(L, 1);
	return 1;
}

int ModApiFmMob::l_native_village_build_batch_items(lua_State *L)
{
	lua_newtable(L);
	const int keep = lua_gettop(L);
	if (!lua_istable(L, 1))
		return 1;
	lua_Integer first_step = 1;
	if (!lua_isnoneornil(L, 2) && lua_isnumber(L, 2)) {
		const lua_Number value = lua_tonumber(L, 2);
		if (std::isfinite(value) && value >= 1 && std::floor(value) == value)
			first_step = static_cast<lua_Integer>(value);
	}
	const lua_Integer count = std::min<lua_Integer>(
			static_cast<lua_Integer>(lua_objlen(L, 1)), FM_STOCK_JOB_LIMIT);
	for (lua_Integer index = first_step; index <= count; ++index) {
		lua_rawgeti(L, 1, index);
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "item");
			if (lua_type(L, -1) == LUA_TSTRING) {
				lua_pushboolean(L, true);
				lua_pushvalue(L, -2);
				lua_insert(L, -2);
				lua_settable(L, keep);
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	return 1;
}
