// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace
{
struct Crop
{
	std::string node;
	std::string plant;
	std::string seed;
	std::string harvest;
	lua_Number steps = 0;
};

int absoluteIndex(lua_State *L, int index)
{
	return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}

std::vector<int> absoluteArguments(lua_State *L, std::initializer_list<int> args)
{
	std::vector<int> result;
	result.reserve(args.size());
	for (int arg : args)
		result.push_back(absoluteIndex(L, arg));
	return result;
}

bool callFunction(lua_State *L, int function, const std::vector<int> &args, int results)
{
	function = absoluteIndex(L, function);
	if (!lua_isfunction(L, function))
		return false;
	for (int arg : args)
		lua_pushvalue(L, arg);
	lua_call(L, static_cast<int>(args.size()), results);
	return true;
}

bool callApi(lua_State *L, int api, const char *name, std::initializer_list<int> args,
		int results)
{
	const auto absolute_args = absoluteArguments(L, args);
	api = absoluteIndex(L, api);
	lua_getfield(L, api, name);
	const int function = lua_gettop(L);
	if (!lua_isfunction(L, function)) {
		lua_pop(L, 1);
		return false;
	}
	return callFunction(L, function, absolute_args, results);
}

int loadVillage(lua_State *L, int api, int id, std::initializer_list<const char *> fields)
{
	api = absoluteIndex(L, api);
	id = absoluteIndex(L, id);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "native_village_store_fields");
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) {
		lua_pushvalue(L, id);
		lua_createtable(L, 0, static_cast<int>(fields.size()));
		int index = 1;
		for (const char *field : fields) {
			lua_pushstring(L, field);
			lua_rawseti(L, -2, index++);
		}
		lua_call(L, 2, 1);
		if (lua_istable(L, -1))
			return lua_gettop(L);
		lua_pop(L, 1);
	} else {
		lua_pop(L, 1);
	}
	lua_getfield(L, api, "_load");
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushvalue(L, id);
	lua_call(L, 1, 1);
	return lua_istable(L, -1) ? lua_gettop(L) : 0;
}

bool hasSeedSlot(lua_State *L, int api, int village_id, int actor, const char *seed)
{
	const int base = lua_gettop(L);
	lua_pushstring(L, seed);
	const int seed_index = lua_gettop(L);
	if (!callApi(L, api, "find_unreserved_stockpile_slot",
				{village_id, actor, seed_index}, 2)) {
		lua_settop(L, base);
		return false;
	}
	const int first_result = lua_gettop(L) - 1;
	const bool found = !lua_isnil(L, first_result) && lua_toboolean(L, first_result);
	lua_settop(L, base);
	return found;
}

int getAreaCursor(lua_State *L, int id, int area, const char *kind)
{
	lua_pushvalue(L, lua_upvalueindex(3));
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushstring(L, kind);
	lua_pushvalue(L, id);
	lua_pushvalue(L, area);
	lua_call(L, 3, 1);
	return lua_istable(L, -1) ? lua_gettop(L) : 0;
}

lua_Integer cursorValue(lua_State *L, int state)
{
	lua_getfield(L, state, "cursor");
	const lua_Number number = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 1);
	if (!std::isfinite(number) || number < 0 || std::floor(number) != number ||
			number > static_cast<lua_Number>(std::numeric_limits<lua_Integer>::max()))
		return 0;
	return static_cast<lua_Integer>(number);
}

void setCursor(lua_State *L, int state, int survey)
{
	lua_getfield(L, survey, "next_cursor");
	const lua_Integer next =
			lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1)) &&
							lua_tonumber(L, -1) >= 0 &&
							lua_tonumber(L, -1) <=
									static_cast<lua_Number>(
											std::numeric_limits<lua_Integer>::max())
					? static_cast<lua_Integer>(lua_tonumber(L, -1))
					: 0;
	lua_pop(L, 1);
	lua_pushinteger(L, next);
	lua_setfield(L, state, "cursor");
}

bool callFarmingReplant(lua_State *L, int job)
{
	lua_pushvalue(L, lua_upvalueindex(2));
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return false;
	}
	lua_pushvalue(L, job);
	lua_call(L, 1, 1);
	const bool result = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return result;
}

bool itemName(lua_State *L, int stack, std::string *name)
{
	stack = absoluteIndex(L, stack);
	const int base = lua_gettop(L);
	lua_getglobal(L, "ItemStack");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, stack);
	lua_call(L, 1, 1);
	lua_getfield(L, -1, "get_name");
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushvalue(L, -2);
	lua_call(L, 1, 1);
	const bool valid = lua_type(L, -1) == LUA_TSTRING;
	if (valid)
		*name = lua_tostring(L, -1);
	lua_settop(L, base);
	return valid;
}

bool readCropDefinition(lua_State *L, int node_name, int plants, int registered_nodes,
		int registered_items, Crop *crop)
{
	if (lua_type(L, node_name) != LUA_TSTRING)
		return false;
	const std::string full_name = lua_tostring(L, node_name);
	const std::size_t colon = full_name.find(':');
	const std::size_t underscore = full_name.rfind('_');
	if (colon == std::string::npos || colon == 0 || underscore == std::string::npos ||
			underscore <= colon + 1 || underscore + 1 >= full_name.size() ||
			full_name.find(':', colon + 1) != std::string::npos)
		return false;
	const std::string modname = full_name.substr(0, colon);
	const std::string plantname = full_name.substr(colon + 1, underscore - colon - 1);
	const std::string stage_text = full_name.substr(underscore + 1);
	if (plantname.empty() ||
			!std::all_of(stage_text.begin(), stage_text.end(),
					[](unsigned char value) { return value >= '0' && value <= '9'; }))
		return false;
	for (unsigned char value : modname + plantname) {
		if (!((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
					(value >= '0' && value <= '9') || value == '_' || value == '-'))
			return false;
	}
	int stage = 0;
	for (char value : stage_text) {
		if (stage > 100000)
			return false;
		stage = stage * 10 + value - '0';
	}
	lua_getfield(L, plants, plantname.c_str());
	const int plant = lua_gettop(L);
	if (!lua_istable(L, plant)) {
		lua_pop(L, 1);
		return false;
	}
	lua_getfield(L, plant, "steps");
	const bool mature = lua_isnumber(L, -1) && lua_tonumber(L, -1) == stage;
	const lua_Number steps = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
	lua_pop(L, 2);
	if (!mature)
		return false;
	const std::string seed = modname + ":seed_" + plantname;
	const std::string harvest = modname + ":" + plantname;
	lua_getfield(L, registered_nodes, seed.c_str());
	const bool seed_registered = !lua_isnil(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, registered_items, harvest.c_str());
	const bool harvest_registered = !lua_isnil(L, -1);
	lua_pop(L, 1);
	if (!seed_registered || !harvest_registered)
		return false;
	crop->node = full_name;
	crop->plant = plantname;
	crop->seed = seed;
	crop->harvest = harvest;
	crop->steps = steps;
	return true;
}

bool itemGroupEquals(lua_State *L, const std::string &node, const std::string &group,
		lua_Number expected)
{
	const int base = lua_gettop(L);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "get_item_group");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		return false;
	}
	lua_pushlstring(L, node.data(), node.size());
	lua_pushlstring(L, group.data(), group.size());
	lua_call(L, 2, 1);
	const bool matches = lua_isnumber(L, -1) && lua_tonumber(L, -1) == expected;
	lua_settop(L, base);
	return matches;
}

void addManagedCropNodes(lua_State *L, int mature_nodes, const std::vector<Crop> &crops)
{
	for (const Crop &crop : crops) {
		lua_pushlstring(L, crop.node.data(), crop.node.size());
		lua_pushboolean(L, true);
		lua_settable(L, mature_nodes);
	}
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_register_crop_planner_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	for (int index = 2; index <= 4; ++index)
		luaL_checktype(L, index, LUA_TFUNCTION);
	lua_pushvalue(L, 1);
	for (int index = 2; index <= 4; ++index)
		lua_pushvalue(L, index);
	lua_pushcclosure(L, l_native_village_plan_default_wheat_harvest, 4);
	lua_setfield(L, 1, "plan_default_wheat_harvest");
	return 0;
}

int ModApiFmVillagePlanning::l_native_village_plan_default_wheat_harvest(lua_State *L)
{
	if (lua_type(L, 1) != LUA_TSTRING)
		return 0;
	const int base = lua_gettop(L);
	const int api = lua_upvalueindex(1);
	const int village = loadVillage(L, api, 1, {"jobs", "residents", "resource_areas"});
	if (!village) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, village, "jobs");
	const int jobs = lua_gettop(L);
	if (!lua_istable(L, jobs)) {
		lua_settop(L, base);
		return 0;
	}
	lua_Integer managed_count = 0;
	for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "managed_adapter");
		const bool managed = lua_type(L, -1) == LUA_TSTRING &&
							 (std::string_view(lua_tostring(L, -1)) == "wheat" ||
									 std::string_view(lua_tostring(L, -1)) == "crop");
		lua_pop(L, 1);
		if (managed) {
			++managed_count;
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "returning_seed");
		const bool returning_seed = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!returning_seed) {
			lua_getfield(L, job, "kind");
			const std::string kind =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
			lua_pop(L, 1);
			lua_getfield(L, job, "plant_phase");
			const bool uncommitted_wheat =
					kind == "plant_wheat" &&
					(lua_type(L, -1) != LUA_TSTRING ||
							std::string_view(lua_tostring(L, -1)) != "committed");
			lua_pop(L, 1);
			const bool blocks_harvest =
					callFarmingReplant(L, job) || kind == "fetch_wheat_seed" ||
					kind == "plant_crop" || kind == "fetch_crop_seed" ||
					kind == "prepare_soil" || uncommitted_wheat;
			if (blocks_harvest) {
				lua_settop(L, base);
				return 0;
			}
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "residents");
	const int residents = lua_gettop(L);
	if (!lua_istable(L, residents)) {
		lua_settop(L, base);
		return 0;
	}
	lua_Integer resident_count = 0;
	lua_pushnil(L);
	while (lua_next(L, residents)) {
		++resident_count;
		lua_pop(L, 1);
	}
	const lua_Integer harvest_limit =
			std::min<lua_Integer>(4, std::max<lua_Integer>(1, resident_count));
	if (managed_count >= harvest_limit) {
		lua_settop(L, base);
		return 0;
	}
	lua_newtable(L);
	const int returning = lua_gettop(L);
	for (std::size_t index = 1, count = lua_objlen(L, jobs); index <= count; ++index) {
		lua_rawgeti(L, jobs, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "returning_seed");
			const bool is_returning = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (is_returning) {
				lua_getfield(L, -1, "resident");
				if (!lua_isnil(L, -1)) {
					lua_pushvalue(L, -1);
					lua_pushboolean(L, true);
					lua_settable(L, returning);
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	while (lua_next(L, residents)) {
		const int resident_id = lua_gettop(L) - 1;
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "carried");
			const bool carrying = lua_type(L, -1) == LUA_TSTRING && lua_objlen(L, -1) > 0;
			const int carried = lua_gettop(L);
			if (carrying) {
				lua_pushvalue(L, resident_id);
				lua_gettable(L, returning);
				const bool returning_seed = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				std::string name;
				const bool wheat_seed = !returning_seed && itemName(L, carried, &name) &&
										name == "farming:seed_wheat";
				if (wheat_seed) {
					lua_pop(L, 2);
					lua_settop(L, base);
					return 0;
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	lua_getfield(L, village, "resource_areas");
	const int areas = lua_gettop(L);
	if (!lua_istable(L, areas)) {
		lua_settop(L, base);
		return 0;
	}
	const int village_id = 1;
	for (std::size_t area_index = 1, area_count = lua_objlen(L, areas);
			area_index <= area_count && managed_count < harvest_limit; ++area_index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(area_index));
		const int area = lua_gettop(L);
		if (!lua_istable(L, area)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, area, "kind");
		const bool field = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "field";
		lua_pop(L, 1);
		lua_getfield(L, area, "actor");
		const int actor = lua_gettop(L);
		if (!field || lua_type(L, actor) != LUA_TSTRING ||
				!hasSeedSlot(L, api, village_id, actor, "farming:seed_wheat")) {
			lua_pop(L, 2);
			continue;
		}
		const int state = getAreaCursor(L, village_id, area, "crop");
		if (!state) {
			lua_settop(L, area - 1);
			continue;
		}
		const lua_Integer cursor = cursorValue(L, state);
		lua_getfield(L, area, "id");
		const int area_id = lua_gettop(L);
		lua_pushinteger(L, cursor);
		const int cursor_index = lua_gettop(L);
		lua_pushinteger(L, 32);
		const int survey_limit = lua_gettop(L);
		if (!callApi(L, api, "survey_default_wheat_field",
					{village_id, area_id, cursor_index, survey_limit}, 1) ||
				!lua_istable(L, -1)) {
			lua_settop(L, area - 1);
			continue;
		}
		const int survey = lua_gettop(L);
		setCursor(L, state, survey);
		lua_getfield(L, survey, "mature");
		const int mature = lua_gettop(L);
		if (lua_istable(L, mature)) {
			for (std::size_t entry_index = 1, count = lua_objlen(L, mature);
					entry_index <= count && managed_count < harvest_limit;
					++entry_index) {
				lua_rawgeti(L, mature, static_cast<lua_Integer>(entry_index));
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				const int entry = lua_gettop(L);
				lua_getfield(L, entry, "soil");
				const int soil = lua_gettop(L);
				if (lua_istable(L, soil)) {
					lua_pushboolean(L, true);
					const int planned = lua_gettop(L);
					if (callApi(L, api, "queue_wheat_harvest",
								{village_id, area_id, soil, planned}, 2) &&
							!lua_isnil(L, lua_gettop(L) - 1)) {
						++managed_count;
						if (managed_count >= harvest_limit) {
							lua_pushvalue(L, lua_gettop(L) - 1);
							return 1;
						}
					}
				}
				lua_settop(L, entry);
			}
		}
		lua_settop(L, area - 1);
	}

	lua_getglobal(L, "farming");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		return 0;
	}
	lua_getfield(L, -1, "registered_plants");
	const int plants = lua_gettop(L);
	if (!lua_istable(L, plants)) {
		lua_settop(L, base);
		return 0;
	}
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "registered_nodes");
	lua_getfield(L, -2, "registered_items");
	lua_remove(L, -3);
	const int registered_nodes = lua_gettop(L) - 1;
	const int registered_items = lua_gettop(L);
	if (!lua_istable(L, registered_nodes) || !lua_istable(L, registered_items)) {
		lua_settop(L, base);
		return 0;
	}
	std::map<std::string, Crop> crop_by_harvest;
	std::map<std::string, Crop> crop_by_node;
	lua_pushnil(L);
	while (lua_next(L, registered_nodes)) {
		Crop crop;
		if (readCropDefinition(
					L, -2, plants, registered_nodes, registered_items, &crop) &&
				itemGroupEquals(L, crop.node, crop.plant, crop.steps)) {
			crop_by_node[crop.node] = crop;
			crop_by_harvest[crop.harvest] = crop;
		}
		lua_pop(L, 1);
	}
	if (crop_by_harvest.empty()) {
		lua_settop(L, base);
		return 0;
	}
	for (std::size_t area_index = 1, area_count = lua_objlen(L, areas);
			area_index <= area_count && managed_count < harvest_limit; ++area_index) {
		lua_rawgeti(L, areas, static_cast<lua_Integer>(area_index));
		const int area = lua_gettop(L);
		if (!lua_istable(L, area)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, area, "kind");
		const bool field = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "field";
		lua_pop(L, 1);
		if (!field) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, area, "actor");
		const int actor = lua_gettop(L);
		if (lua_type(L, actor) != LUA_TSTRING ||
				!callApi(L, api, "get_stock_shortages", {village_id, actor}, 1) ||
				!lua_istable(L, -1)) {
			lua_settop(L, area);
			lua_pop(L, 1);
			continue;
		}
		const int shortages = lua_gettop(L);
		std::map<std::string, lua_Number> unmet;
		for (std::size_t shortage_index = 1, count = lua_objlen(L, shortages);
				shortage_index <= count; ++shortage_index) {
			lua_rawgeti(L, shortages, static_cast<lua_Integer>(shortage_index));
			if (!lua_istable(L, -1)) {
				lua_pop(L, 1);
				continue;
			}
			const int shortage = lua_gettop(L);
			lua_getfield(L, shortage, "name");
			const std::string name =
					lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
			lua_pop(L, 1);
			lua_getfield(L, shortage, "pending_transfers");
			const bool no_pending =
					lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 0;
			lua_pop(L, 1);
			if (name.empty() || !no_pending ||
					crop_by_harvest.find(name) == crop_by_harvest.end()) {
				lua_pop(L, 1);
				continue;
			}
			lua_pushvalue(L, lua_upvalueindex(4));
			lua_pushvalue(L, shortage);
			lua_call(L, 1, 1);
			const lua_Number wanted = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
			if (!std::isfinite(wanted) || wanted <= 0) {
				lua_pop(L, 1);
				continue;
			}
			lua_getfield(L, shortage, "desired");
			lua_Number desired = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
			if (!std::isfinite(desired) || desired <= 0)
				desired = std::max<lua_Number>(1, wanted);
			unmet[name] = wanted / desired;
			lua_pop(L, 1);
		}
		std::vector<std::string> names;
		for (const auto &[name, value] : unmet) {
			(void)value;
			names.push_back(name);
		}
		std::sort(names.begin(), names.end(),
				[&unmet](const std::string &left, const std::string &right) {
					if (unmet[left] != unmet[right])
						return unmet[left] > unmet[right];
					return left < right;
				});
		std::vector<Crop> available_crops;
		for (const std::string &name : names) {
			const Crop &crop = crop_by_harvest.at(name);
			if (hasSeedSlot(L, api, village_id, actor, crop.seed.c_str()))
				available_crops.push_back(crop);
		}
		if (available_crops.empty()) {
			lua_settop(L, area);
			lua_pop(L, 1);
			continue;
		}
		const int state = getAreaCursor(L, village_id, area, "registered_crop");
		if (!state) {
			lua_settop(L, area);
			lua_pop(L, 1);
			continue;
		}
		const lua_Integer cursor = cursorValue(L, state);
		lua_getfield(L, area, "id");
		const int area_id = lua_gettop(L);
		lua_pushinteger(L, cursor);
		const int cursor_index = lua_gettop(L);
		lua_pushinteger(L, 32);
		const int limit_index = lua_gettop(L);
		lua_newtable(L);
		const int mature_nodes = lua_gettop(L);
		addManagedCropNodes(L, mature_nodes, available_crops);
		if (!callApi(L, api, "survey_default_wheat_field",
					{village_id, area_id, cursor_index, limit_index, mature_nodes}, 1) ||
				!lua_istable(L, -1)) {
			lua_settop(L, area);
			lua_pop(L, 1);
			continue;
		}
		const int survey = lua_gettop(L);
		setCursor(L, state, survey);
		lua_getfield(L, survey, "mature");
		const int mature = lua_gettop(L);
		if (lua_istable(L, mature)) {
			for (std::size_t entry_index = 1, count = lua_objlen(L, mature);
					entry_index <= count && managed_count < harvest_limit;
					++entry_index) {
				lua_rawgeti(L, mature, static_cast<lua_Integer>(entry_index));
				if (!lua_istable(L, -1)) {
					lua_pop(L, 1);
					continue;
				}
				const int entry = lua_gettop(L);
				lua_getfield(L, entry, "name");
				const std::string name =
						lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
				lua_pop(L, 1);
				const auto crop = crop_by_node.find(name);
				if (crop == crop_by_node.end() ||
						unmet.find(crop->second.harvest) == unmet.end() ||
						!hasSeedSlot(
								L, api, village_id, actor, crop->second.seed.c_str())) {
					lua_pop(L, 1);
					continue;
				}
				lua_getfield(L, entry, "soil");
				const int soil = lua_gettop(L);
				if (lua_istable(L, soil)) {
					lua_pushlstring(
							L, crop->second.node.data(), crop->second.node.size());
					const int crop_node = lua_gettop(L);
					lua_pushboolean(L, true);
					const int planned = lua_gettop(L);
					if (callApi(L, api, "queue_registered_crop_harvest",
								{village_id, area_id, soil, crop_node, planned}, 2) &&
							!lua_isnil(L, lua_gettop(L) - 1)) {
						++managed_count;
						if (managed_count >= harvest_limit) {
							lua_pushvalue(L, lua_gettop(L) - 1);
							return 1;
						}
					}
				}
				lua_settop(L, entry);
			}
		}
		lua_settop(L, area);
		lua_pop(L, 1);
	}
	lua_settop(L, base);
	return 0;
}
