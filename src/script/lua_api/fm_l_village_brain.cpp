// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/l_object.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_trace.h"
#include "server/fm_village_brain.h"
#include "server/fm_village_core.h"
#include "server.h"
#include "filesys.h"
#include "settings.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <fstream>
#include <limits>
#include <new>
#include <string>
#include <string_view>

namespace
{
constexpr char META[] = "freeminer.village_brain";
struct Context
{
	fm_village_brain::Model model;
	fm_village_brain::JobModel job_model;
	bool has_activity_model = false;
	bool has_job_model = false;
	fm_village_brain::Mode mode;
	fm_village_brain::TreeKind tree;
	fm_village_brain::TreeDefinition activity_tree;
	fm_village_brain::ActivityTimingBook activity_timing;
};

bool model_tree_matches(const std::string &model_path, std::string_view expected_tree)
{
	if (expected_tree.empty())
		return true;
	std::ifstream sidecar(model_path + ".tree", std::ios::binary);
	if (!sidecar.is_open())
		return true; // Existing model assets predate tree sidecars.
	std::string tree;
	std::getline(sidecar, tree);
	const bool matches =
			tree == expected_tree || (tree == "npc" && expected_tree != "earth_citizen");
	return matches && sidecar.peek() == std::char_traits<char>::eof();
}

int destroy_context(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	context->~Context();
	return 0;
}

int checked_day(lua_State *L, int index)
{
	if (!lua_isnumber(L, index))
		return luaL_argerror(L, index, "day must be an integer");
	const double day = lua_tonumber(L, index);
	if (!std::isfinite(day) || std::floor(day) != day ||
			day < std::numeric_limits<int>::min() ||
			day > std::numeric_limits<int>::max())
		return luaL_argerror(L, index, "day must be an integer");
	return static_cast<int>(day);
}

int checked_meal_slot(lua_State *L, int index)
{
	const std::string_view name(luaL_checkstring(L, index));
	if (name == "breakfast")
		return 0;
	if (name == "lunch")
		return 1;
	if (name == "dinner")
		return 2;
	return luaL_argerror(L, index, "invalid meal slot");
}
} // namespace

int ModApiFmMob::l_native_village_brain_mandatory(lua_State *L)
{
	for (int index = 1; index <= 4; ++index) {
		if (!lua_isboolean(L, index))
			return luaL_argerror(L, index, "expected a boolean state flag");
	}
	const auto mandatory = fm_village_brain::mandatory_activity(lua_toboolean(L, 1),
			lua_toboolean(L, 2), lua_toboolean(L, 3), lua_toboolean(L, 4));
	lua_pushinteger(L, static_cast<lua_Integer>(mandatory));
	return 1;
}

int ModApiFmMob::l_native_village_brain_work_open(lua_State *L)
{
	const lua_Integer day = luaL_checkinteger(L, 1);
	const double timeofday = luaL_checknumber(L, 2);
	const lua_Integer weekday_origin = luaL_checkinteger(L, 3);
	const lua_Integer market_day = luaL_checkinteger(L, 4);
	const lua_Integer weekend_mask = luaL_checkinteger(L, 5);
	const lua_Integer workplace_kind = luaL_checkinteger(L, 6);
	const auto boolean = [L](int index) -> bool {
		if (!lua_isboolean(L, index)) {
			luaL_argerror(L, index, "expected a boolean schedule flag");
			return false;
		}
		return lua_toboolean(L, index) != 0;
	};
	const bool evening_shift = boolean(7);
	const bool home_schedule = boolean(8);
	const bool day_schedule = boolean(9);
	const bool weekend_schedule = boolean(10);
	const bool rain_shelter = boolean(11);
	const double work_start = luaL_checknumber(L, 12);
	const bool schedule_enabled = boolean(13);
	const bool workplaces_enabled = boolean(14);
	if (day < std::numeric_limits<int>::min() || day > std::numeric_limits<int>::max() ||
			weekday_origin < 0 || weekday_origin > 6 || market_day < 0 ||
			market_day > 6 || weekend_mask < 0 || weekend_mask > 127 ||
			workplace_kind < 0 || workplace_kind > std::numeric_limits<int>::max())
		return luaL_argerror(L, 1, "invalid Earth citizen schedule input");
	lua_pushboolean(
			L, fm_village_brain::earth_citizen_work_open(static_cast<int>(day), timeofday,
					   static_cast<int>(weekday_origin), static_cast<int>(market_day),
					   static_cast<unsigned int>(weekend_mask),
					   static_cast<int>(workplace_kind), evening_shift, home_schedule,
					   day_schedule, weekend_schedule, rain_shelter, work_start,
					   schedule_enabled, workplaces_enabled));
	return 1;
}

int ModApiFmMob::l_native_village_brain_meal_windows(lua_State *L)
{
	const bool low_satiety = lua_toboolean(L, 2) != 0;
	const auto windows = fm_village_brain::earth_citizen_meal_windows(
			luaL_checknumber(L, 1), low_satiety);
	lua_pushboolean(L, windows.breakfast);
	lua_pushboolean(L, windows.lunch);
	lua_pushboolean(L, windows.dinner);
	lua_pushstring(L, windows.current_slot);
	lua_pushboolean(L, windows.meal_due);
	lua_pushboolean(L, windows.early_meal);
	return 6;
}

int ModApiFmMob::l_native_village_brain_earth_mob_schedule(lua_State *L)
{
	const lua_Integer day = luaL_checkinteger(L, 1);
	const double timeofday = luaL_checknumber(L, 2);
	const lua_Integer weekday_origin = luaL_checkinteger(L, 3);
	const lua_Integer weekend_mask = luaL_checkinteger(L, 4);
	if (!lua_isboolean(L, 5) || !lua_isboolean(L, 6))
		return luaL_argerror(L, 5, "expected schedule booleans");
	if (day < std::numeric_limits<int>::min() || day > std::numeric_limits<int>::max() ||
			weekday_origin < 0 || weekday_origin > 6 || weekend_mask < 0 ||
			weekend_mask > 127)
		return luaL_argerror(L, 1, "invalid Earth mob schedule input");
	const auto state = fm_village_brain::earth_mob_schedule_state(static_cast<int>(day),
			timeofday, static_cast<int>(weekday_origin),
			static_cast<unsigned int>(weekend_mask), lua_toboolean(L, 5),
			lua_toboolean(L, 6));
	const char *schedule =
			state.schedule == fm_village_brain::EarthMobSchedule::Day		? "day"
			: state.schedule == fm_village_brain::EarthMobSchedule::Weekend ? "weekend"
																			: "home";
	lua_pushstring(L, schedule);
	lua_pushinteger(L, state.roam_radius);
	lua_pushboolean(L, state.rain_shelter);
	return 3;
}

int ModApiFmMob::l_native_village_brain_calendar(lua_State *L)
{
	const lua_Integer day = luaL_checkinteger(L, 1);
	const lua_Integer weekday_origin = luaL_checkinteger(L, 2);
	const lua_Integer market_day = luaL_checkinteger(L, 3);
	const lua_Integer weekend_mask = luaL_checkinteger(L, 4);
	const lua_Integer workplace_kind = luaL_checkinteger(L, 5);
	if (!lua_isboolean(L, 6))
		return luaL_argerror(L, 6, "expected weekend schedule boolean");
	if (day < std::numeric_limits<int>::min() || day > std::numeric_limits<int>::max() ||
			weekday_origin < 0 || weekday_origin > 6 || market_day < 0 ||
			market_day > 6 || weekend_mask < 0 || weekend_mask > 127 ||
			workplace_kind < 0 || workplace_kind > std::numeric_limits<int>::max())
		return luaL_argerror(L, 1, "invalid Earth citizen calendar input");
	const auto calendar = fm_village_brain::earth_citizen_calendar(static_cast<int>(day),
			static_cast<int>(weekday_origin), static_cast<int>(market_day),
			static_cast<unsigned int>(weekend_mask), static_cast<int>(workplace_kind),
			lua_toboolean(L, 6));
	lua_pushinteger(L, calendar.weekday);
	lua_pushboolean(L, calendar.weekend_day);
	lua_pushboolean(L, calendar.market_workday);
	lua_pushboolean(L, calendar.market_shopping_day);
	return 4;
}

int ModApiFmMob::l_native_village_brain_visit_window(lua_State *L)
{
	const std::string_view kind = luaL_checkstring(L, 1);
	const lua_Integer day = luaL_checkinteger(L, 2);
	size_t home_length = 0;
	size_t route_length = 0;
	const char *home_data = luaL_checklstring(L, 3, &home_length);
	const char *route_data = luaL_checklstring(L, 4, &route_length);
	size_t friend_length = 0;
	const char *friend_data = luaL_optlstring(L, 5, "", &friend_length);
	if ((kind != "market" && kind != "weekend") || home_length == 0 ||
			home_length > 128 || route_length == 0 || route_length > 128 ||
			friend_length > 128 || day < std::numeric_limits<int>::min() ||
			day > std::numeric_limits<int>::max())
		return luaL_argerror(L, 1, "invalid Earth citizen visit window input");
	const auto window = fm_village_brain::earth_citizen_visit_window(kind == "weekend",
			static_cast<int>(day), std::string_view(home_data, home_length),
			std::string_view(route_data, route_length),
			std::string_view(friend_data, friend_length));
	lua_pushnumber(L, window.start);
	lua_pushnumber(L, window.end);
	return 2;
}

int ModApiFmMob::l_native_village_brain_work_start(lua_State *L)
{
	const lua_Integer day = luaL_checkinteger(L, 1);
	size_t home_length = 0;
	const char *home_data = luaL_checklstring(L, 2, &home_length);
	const lua_Integer stagger_minutes = luaL_checkinteger(L, 3);
	if (day < std::numeric_limits<int>::min() || day > std::numeric_limits<int>::max() ||
			home_length == 0 || home_length > 128 || stagger_minutes < 0 ||
			stagger_minutes > 120)
		return luaL_argerror(L, 1, "invalid Earth citizen work start input");
	lua_pushnumber(L, fm_village_brain::earth_citizen_work_start(static_cast<int>(day),
							  std::string_view(home_data, home_length),
							  static_cast<unsigned int>(stagger_minutes)));
	return 1;
}

int ModApiFmMob::l_native_village_brain_venue_open(lua_State *L)
{
	size_t schedule_length = 0;
	const char *schedule = luaL_checklstring(L, 1, &schedule_length);
	const lua_Integer day = luaL_checkinteger(L, 2);
	const double timeofday = luaL_checknumber(L, 3);
	const lua_Integer weekday_origin = luaL_checkinteger(L, 4);
	if (day < std::numeric_limits<int>::min() || day > std::numeric_limits<int>::max() ||
			weekday_origin < 0 || weekday_origin > 6)
		return luaL_argerror(L, 2, "invalid Earth citizen venue schedule input");
	lua_pushboolean(
			L, fm_village_brain::earth_citizen_venue_open(
					   std::string_view(schedule, schedule_length), static_cast<int>(day),
					   timeofday, static_cast<int>(weekday_origin)));
	return 1;
}

int ModApiFmMob::l_native_village_brain_meal_needs(lua_State *L)
{
	const double hunger = luaL_optnumber(L, 2, std::numeric_limits<double>::quiet_NaN());
	const auto needs = fm_village_brain::earth_citizen_meal_needs(luaL_checknumber(L, 1),
			hunger, lua_toboolean(L, 3), lua_toboolean(L, 4), lua_toboolean(L, 5),
			lua_toboolean(L, 6), lua_toboolean(L, 7), lua_toboolean(L, 8),
			lua_toboolean(L, 9), lua_toboolean(L, 10), lua_toboolean(L, 11),
			lua_toboolean(L, 12), luaL_checknumber(L, 13), luaL_checknumber(L, 14));
	lua_pushboolean(L, needs.lunch);
	lua_pushboolean(L, needs.dinner);
	lua_pushboolean(L, needs.emergency);
	return 3;
}

int ModApiFmMob::l_native_village_brain_context(lua_State *L)
{
	const std::string mode = luaL_checkstring(L, 1);
	size_t name_length = 0;
	const char *name_data = luaL_checklstring(L, 2, &name_length);
	const std::string name(name_data, name_length);
	size_t job_name_length = 0;
	const char *job_name_data =
			lua_isnoneornil(L, 4) ? "" : luaL_checklstring(L, 4, &job_name_length);
	const std::string job_name(job_name_data, job_name_length);
	const std::string tree_name =
			lua_isnoneornil(L, 3) ? "villager" : luaL_checkstring(L, 3);
	const bool earth_citizen = tree_name == "earth_citizen";
	auto tree = fm_village_brain::TreeKind::Villager;
	if (earth_citizen)
		tree = fm_village_brain::TreeKind::EarthCitizen;
	else if (tree_name == "farmer")
		tree = fm_village_brain::TreeKind::Farmer;
	else if (tree_name == "lumberjack")
		tree = fm_village_brain::TreeKind::Lumberjack;
	else if (tree_name == "guard")
		tree = fm_village_brain::TreeKind::Guard;
	else if (tree_name == "builder")
		tree = fm_village_brain::TreeKind::Builder;
	else if (tree_name == "miner")
		tree = fm_village_brain::TreeKind::Miner;
	else if (tree_name == "gatherer")
		tree = fm_village_brain::TreeKind::Gatherer;
	const bool rules_mode = mode == "rules";
	bool enabled = true;
	if (g_settings)
		g_settings->getBoolNoEx("fm_mob_brain_enabled", enabled);
	if ((!rules_mode && (!enabled || (mode != "shadow" && mode != "active"))) ||
			(tree_name != "villager" && !earth_citizen && tree_name != "farmer" &&
					tree_name != "lumberjack" && tree_name != "guard" &&
					tree_name != "builder" && tree_name != "miner" &&
					tree_name != "gatherer") ||
			(!rules_mode && name.empty() && job_name.empty()) ||
			(!rules_mode && (name.size() > 128 || name.find('\0') != std::string::npos ||
									name.find('/') != std::string::npos ||
									name.find('\\') != std::string::npos || name == "." ||
									name == "..")) ||
			(!rules_mode && !job_name.empty() &&
					(job_name.size() > 128 || job_name.find('\0') != std::string::npos ||
							job_name.find('/') != std::string::npos ||
							job_name.find('\\') != std::string::npos || job_name == "." ||
							job_name == "..")) ||
			!getServer(L)) {
		lua_pushnil(L);
		return 1;
	}
	fm_village_brain::Model model;
	fm_village_brain::JobModel job_model;
	bool has_activity_model = false;
	bool has_job_model = false;
	if (!rules_mode) {
		const auto load_data = [&](const std::string &filename) {
			std::string data;
			if (filename.empty())
				return data;
			const std::string model_path = getServer(L)->getWorldPath() + DIR_DELIM +
										   "mob_models" + DIR_DELIM + filename;
			if (!model_tree_matches(model_path, fm_village_brain::tree_name(tree)))
				return data;
			std::ifstream input(model_path, std::ios::binary);
			std::array<char, fm_village_brain::JOB_MODEL_SIZE + 1> bytes{};
			input.read(bytes.data(), bytes.size());
			const std::streamsize size = input.gcount();
			if (!input.bad())
				data.assign(bytes.data(), static_cast<std::size_t>(size));
			return data;
		};
		const std::string data = load_data(name);
		if (!name.empty()) {
			if (data.size() == fm_mob_brain::MODEL_SIZE &&
					fm_village_brain::decode(data, model)) {
				// FVN1 activity model.
				has_activity_model = true;
			} else if (data.size() == fm_village_brain::JOB_MODEL_SIZE &&
					   job_name.empty() &&
					   fm_village_brain::decode_job_model(data, job_model)) {
				has_job_model = true;
			} else {
				lua_pushnil(L);
				return 1;
			}
		}
		if (!job_name.empty()) {
			const std::string job_data = load_data(job_name);
			if (job_data.size() != fm_village_brain::JOB_MODEL_SIZE ||
					!fm_village_brain::decode_job_model(job_data, job_model)) {
				lua_pushnil(L);
				return 1;
			}
			has_job_model = true;
		}
	}
	void *storage = lua_newuserdata(L, sizeof(Context));
	new (storage) Context{std::move(model), std::move(job_model), has_activity_model,
			has_job_model,
			rules_mode		   ? fm_village_brain::Mode::Rules
			: mode == "active" ? fm_village_brain::Mode::Active
							   : fm_village_brain::Mode::Shadow,
			tree, fm_village_brain::activity_tree(tree),
			fm_village_brain::ActivityTimingBook{}};
	if (luaL_newmetatable(L, META)) {
		lua_pushcfunction(L, destroy_context);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_village_brain_configured_context(lua_State *L)
{
	const std::string role = luaL_checkstring(L, 1);
	if (role != "earth_citizen" && role != "villager" && role != "farmer" &&
			role != "lumberjack" && role != "guard" && role != "builder" &&
			role != "miner" && role != "gatherer") {
		lua_pushnil(L);
		return 1;
	}
	std::string mode = "rules";
	std::string model;
	std::string job_model;
	std::string shared_mode = "rules";
	std::string shared_model;
	std::string shared_job_model;
	const auto valid_mode = [](const std::string &value) {
		return value == "rules" || value == "shadow" || value == "active";
	};
	if (role == "earth_citizen") {
		if (g_settings) {
			g_settings->getNoEx("fm_earth_citizen_brain_mode", mode);
			g_settings->getNoEx("fm_earth_citizen_brain_model", model);
			g_settings->getNoEx("fm_earth_citizen_brain_job_model", job_model);
		}
		if (!valid_mode(mode))
			mode = "rules";
	} else if (g_settings) {
		g_settings->getNoEx("fm_village_brain_mode", shared_mode);
		g_settings->getNoEx("fm_village_brain_model", shared_model);
		g_settings->getNoEx("fm_village_brain_job_model", shared_job_model);
	}
	if (role != "earth_citizen") {
		if (!valid_mode(shared_mode))
			shared_mode = "rules";
		mode = shared_mode;
		model = shared_model;
		job_model = shared_job_model;
	}
	if (role != "villager" && role != "earth_citizen" && g_settings) {
		std::string configured;
		g_settings->getNoEx("fm_village_brain_" + role + "_mode", configured);
		if (!configured.empty() && valid_mode(configured))
			mode = configured;
		configured.clear();
		g_settings->getNoEx("fm_village_brain_" + role + "_model", configured);
		if (!configured.empty())
			model = configured;
		configured.clear();
		g_settings->getNoEx("fm_village_brain_" + role + "_job_model", configured);
		if (!configured.empty())
			job_model = configured;
	}
	const auto invoke_context = [L, &role](const std::string &selected_mode,
										const std::string &selected_model,
										const std::string &selected_job_model) {
		lua_settop(L, 0);
		lua_pushlstring(L, selected_mode.data(), selected_mode.size());
		lua_pushlstring(L, selected_model.data(), selected_model.size());
		lua_pushlstring(L, role.data(), role.size());
		lua_pushlstring(L, selected_job_model.data(), selected_job_model.size());
		return ModApiFmMob::l_native_village_brain_context(L);
	};
	int results = invoke_context(mode, model, job_model);
	if (lua_isnil(L, -1) && role != "villager" && role != "earth_citizen" &&
			(mode != shared_mode || model != shared_model ||
					job_model != shared_job_model))
		results = invoke_context(shared_mode, shared_model, shared_job_model);
	bool has_job_model = false;
	if (lua_type(L, -1) == LUA_TUSERDATA) {
		auto *context = static_cast<Context *>(luaL_checkudata(L, -1, META));
		has_job_model = context->has_job_model;
	}
	lua_pushboolean(L, has_job_model);
	++results;
	return results;
}

int ModApiFmMob::l_native_village_brain_context_mode(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	const char *mode = context->mode == fm_village_brain::Mode::Rules	 ? "rules"
					   : context->mode == fm_village_brain::Mode::Active ? "active"
																		 : "shadow";
	lua_pushstring(L, mode);
	return 1;
}

int ModApiFmMob::l_native_village_brain_decide(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	const double jobs = luaL_checknumber(L, 2);
	if (!lua_isnoneornil(L, 5) && !lua_isboolean(L, 5))
		return luaL_argerror(L, 5, "social availability must be a boolean");
	const bool social_available = lua_toboolean(L, 5) != 0;
	if (!lua_isnoneornil(L, 6) && !lua_isboolean(L, 6))
		return luaL_argerror(L, 6, "tree result request must be a boolean");
	const bool include_tree_flags = lua_toboolean(L, 6) != 0;
	if (!lua_isnoneornil(L, 7) && !lua_isboolean(L, 7))
		return luaL_argerror(L, 7, "meal availability must be a boolean");
	const bool eat_available = lua_toboolean(L, 7) != 0;
	if (!lua_isnoneornil(L, 8) && !lua_isboolean(L, 8))
		return luaL_argerror(L, 8, "forced tree evaluation must be a boolean");
	const bool force_evaluate = lua_toboolean(L, 8) != 0;
	fm_village_brain::Mandatory mandatory;
	if (lua_isnumber(L, 4)) {
		const lua_Integer value = lua_tointeger(L, 4);
		if (value < static_cast<lua_Integer>(fm_village_brain::Mandatory::None) ||
				value > static_cast<lua_Integer>(fm_village_brain::Mandatory::Wake))
			return luaL_argerror(L, 4, "invalid mandatory activity state");
		mandatory = static_cast<fm_village_brain::Mandatory>(value);
	} else {
		const std::string mandatory_name = luaL_optstring(L, 4, "none");
		if (mandatory_name == "none")
			mandatory = fm_village_brain::Mandatory::None;
		else if (mandatory_name == "transfer")
			mandatory = fm_village_brain::Mandatory::Transfer;
		else if (mandatory_name == "carried_item")
			mandatory = fm_village_brain::Mandatory::CarriedItem;
		else if (mandatory_name == "cargo_delivery")
			mandatory = fm_village_brain::Mandatory::CargoDelivery;
		else if (mandatory_name == "quarry_return")
			mandatory = fm_village_brain::Mandatory::QuarryReturn;
		else if (mandatory_name == "sleep")
			mandatory = fm_village_brain::Mandatory::Sleep;
		else if (mandatory_name == "wake")
			mandatory = fm_village_brain::Mandatory::Wake;
		else
			return luaL_argerror(L, 4, "invalid mandatory activity state");
	}
	FmMobSAO *mob = nullptr;
	if (lua_isuserdata(L, 3)) {
		ObjectRef *ref = checkObject<ObjectRef>(L, 3);
		mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
		if (mob && mob->isGone())
			mob = nullptr;
	}
	if ((mandatory == fm_village_brain::Mandatory::Sleep ||
				mandatory == fm_village_brain::Mandatory::Wake) &&
			(!mob || !mob->applyVillageMandatory(context->tree, mandatory))) {
		lua_pushnil(L);
		lua_pushnil(L);
		return 2;
	}
	using fm_village_brain::Activity;
	float health = 1.0f;
	float satiety = 1.0f;
	if (mob) {
		const u16 maximum_hp = mob->getMaxHP();
		if (maximum_hp > 0)
			health = static_cast<float>(mob->getHP()) / maximum_hp;
		const float hunger_max = mob->getDefinition().hunger_max;
		if (hunger_max > 0.0f)
			satiety = mob->getHunger() / hunger_max;
	}
	const std::string identity = mob ? mob->getGUID() : std::string();
	const bool threat_present = mob && (mob->getCurrentGoal() == "flee" ||
											   mob->getCurrentGoal() == "alarm_flee");
	const std::string_view task_status =
			mob ? mob->getTaskMovementStatus() : std::string_view{};
	const bool travel_failure = task_status == "blocked" || task_status == "interrupted";
	const bool cargo_present = mandatory == fm_village_brain::Mandatory::CargoDelivery ||
							   mandatory == fm_village_brain::Mandatory::QuarryReturn;
	const bool transfer_present = mandatory == fm_village_brain::Mandatory::Transfer;
	const bool sleep_available =
			context->tree == fm_village_brain::TreeKind::EarthCitizen && mob &&
			mob->canSetSleepPose();
	const auto activity_mode =
			context->has_activity_model ? context->mode : fm_village_brain::Mode::Rules;
	auto tick = fm_village_brain::tick_activity_brain(context->activity_tree,
			activity_mode, &context->model, jobs, mandatory, health, satiety, identity,
			context->activity_timing, std::chrono::steady_clock::now(), threat_present,
			travel_failure, mob ? mob->getHomeDistanceNormalized() : 0.0f, cargo_present,
			transfer_present, sleep_available, social_available, eat_available,
			force_evaluate);
	if (mob && tick.selected >= 0 &&
			tick.selected <= static_cast<int>(fm_village_brain::Activity::Social))
		tick.selected = static_cast<int>(mob->applyVillageActivity(
				context->tree, static_cast<fm_village_brain::Activity>(tick.selected)));
	if (mob && mob->isLogSelected(FmMobTraceFamily::Brain) && tracestream &&
			context->activity_timing.shouldReportActivity(
					identity, std::chrono::steady_clock::now()) &&
			fm_mob_trace_reserve_brain_capture()) {
		static constexpr const char *activity_names[] = {
				"rest", "work", "deliver", "eat", "sleep", "social"};
		const auto activity_name = [&](int selected) -> const char * {
			return selected >= 0 && selected < static_cast<int>(std::size(activity_names))
						   ? activity_names[selected]
						   : "none";
		};
		const auto tree_name = fm_village_brain::tree_name(context->tree);
		tracestream << "[fm_mob] event=npc_brain_decision schema=fvn1 tree=" << tree_name
					<< " guid=" << identity << " activity_model_id="
					<< (context->has_activity_model ? context->model.network.id : 0)
					<< " mode="
					<< (context->mode == fm_village_brain::Mode::Rules ? "rules"
							   : context->mode == fm_village_brain::Mode::Active
									   ? "active"
									   : "shadow")
					<< " mandatory=" << fm_village_brain::mandatory_name(mandatory)
					<< " rule=" << activity_name(tick.rule_choice)
					<< " selected=" << activity_name(tick.selected)
					<< " committed=" << (tick.neural_committed ? 1 : 0)
					<< " current=" << activity_name(tick.current)
					<< " switch_margin=" << tick.switch_margin
					<< " proposed=" << activity_name(tick.proposed)
					<< " eligible=" << static_cast<unsigned int>(tick.snapshot.eligible)
					<< " inputs=";
		for (const auto value : tick.snapshot.inputs)
			tracestream << value << ',';
		tracestream << " scores=";
		for (const auto value : tick.snapshot.base_scores)
			tracestream << value << ',';
		tracestream << std::endl;
	}
	const auto push_activity = [L](int selected) {
		if (selected < 0 || selected > static_cast<int>(Activity::Social)) {
			lua_pushnil(L);
			return;
		}
		const std::string_view name =
				fm_village_brain::activity_name(static_cast<Activity>(selected));
		lua_pushlstring(L, name.data(), name.size());
	};
	push_activity(tick.selected);
	push_activity(tick.report_proposal ? tick.proposed : -1);
	lua_pushboolean(L, tick.neural_committed);
	if (include_tree_flags) {
		lua_pushboolean(L, tick.continue_job_selection);
		lua_pushboolean(L, tick.social_selected);
		lua_pushboolean(L, tick.defer_optional_activity);
		return 6;
	}
	return 3;
}

int ModApiFmMob::l_native_village_brain_meal_choice(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	const int day = checked_day(L, 3);
	const int slot = checked_meal_slot(L, 4);
	if (!lua_isuserdata(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	ObjectRef *ref = checkObject<ObjectRef>(L, 2);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	const auto selected =
			context->activity_timing.neuralMealChoice(mob->getGUID(), day, slot);
	if (selected)
		lua_pushboolean(L, *selected);
	else
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_brain_set_meal_choice(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	const int day = checked_day(L, 3);
	const int slot = checked_meal_slot(L, 4);
	if (!lua_isboolean(L, 5))
		return luaL_argerror(L, 5, "meal choice must be a boolean");
	if (!lua_isuserdata(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	ObjectRef *ref = checkObject<ObjectRef>(L, 2);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushboolean(L, false);
		return 1;
	}
	context->activity_timing.setNeuralMealChoice(mob->getGUID(), day, slot,
			lua_toboolean(L, 5) != 0, std::chrono::steady_clock::now());
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_brain_social_choice(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	const int day = checked_day(L, 3);
	if (!lua_isuserdata(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	ObjectRef *ref = checkObject<ObjectRef>(L, 2);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	const auto selected =
			context->activity_timing.neuralSocialChoice(mob->getGUID(), day);
	if (selected)
		lua_pushboolean(L, *selected);
	else
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_village_brain_set_social_choice(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	const int day = checked_day(L, 3);
	if (!lua_isboolean(L, 4))
		return luaL_argerror(L, 4, "social choice must be a boolean");
	if (!lua_isuserdata(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	ObjectRef *ref = checkObject<ObjectRef>(L, 2);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushboolean(L, false);
		return 1;
	}
	context->activity_timing.setNeuralSocialChoice(mob->getGUID(), day,
			lua_toboolean(L, 4) != 0, std::chrono::steady_clock::now());
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_village_brain_job_category(lua_State *L)
{
	auto *context = static_cast<Context *>(luaL_checkudata(L, 1, META));
	luaL_checktype(L, 2, LUA_TTABLE);
	const lua_Integer mandatory = luaL_optinteger(L, 4, 0);
	if (mandatory < static_cast<lua_Integer>(fm_village_brain::Mandatory::None) ||
			mandatory > static_cast<lua_Integer>(fm_village_brain::Mandatory::Wake))
		return luaL_argerror(L, 4, "invalid mandatory job state");
	if (!context->has_job_model || context->mode == fm_village_brain::Mode::Rules ||
			mandatory != static_cast<lua_Integer>(fm_village_brain::Mandatory::None)) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushboolean(L, context->has_job_model);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 5;
	}
	const std::size_t count = lua_objlen(L, 2);
	if (count > 512) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 5;
	}
	std::uint32_t eligible = 0;
	bool has_available_candidate = false;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		if (lua_istable(L, -1)) {
			const int entry = lua_gettop(L);
			lua_getfield(L, entry, "available");
			const bool has_availability = lua_isboolean(L, -1);
			const bool available = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (has_availability && !available) {
				lua_pop(L, 1);
				continue;
			}
			has_available_candidate = true;
			lua_getfield(L, entry, "job");
			const bool nested_job = lua_istable(L, -1);
			if (nested_job) {
				lua_getfield(L, -1, "kind");
			} else {
				lua_pop(L, 1);
				lua_getfield(L, entry, "kind");
			}
			if (lua_type(L, -1) == LUA_TSTRING) {
				const std::string_view kind(lua_tostring(L, -1));
				const auto category = fm_village_brain::job_category_for_kind(kind);
				eligible |= 1u << static_cast<unsigned int>(category);
			}
			lua_pop(L, 1);
			if (nested_job)
				lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (!has_available_candidate) {
		lua_pushnil(L);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		return 5;
	}
	eligible |= 1u << static_cast<unsigned int>(fm_village_brain::JobCategory::Any);
	FmMobSAO *mob = nullptr;
	if (lua_isuserdata(L, 3)) {
		ObjectRef *ref = checkObject<ObjectRef>(L, 3);
		mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
		if (mob && mob->isGone())
			mob = nullptr;
	}
	float health = 1.0f;
	float satiety = 1.0f;
	if (mob) {
		const u16 maximum_hp = mob->getMaxHP();
		if (maximum_hp > 0)
			health = static_cast<float>(mob->getHP()) / maximum_hp;
		const float hunger_max = mob->getDefinition().hunger_max;
		if (hunger_max > 0.0f)
			satiety = mob->getHunger() / hunger_max;
	}
	const std::string identity = mob ? mob->getGUID() : std::string();
	const auto now = std::chrono::steady_clock::now();
	if (!identity.empty() &&
			!context->activity_timing.jobChoiceDue(identity, now, eligible)) {
		const int cached = context->activity_timing.jobCategory(identity);
		const bool cached_valid =
				cached >= 0 &&
				cached < static_cast<int>(fm_village_brain::JobCategory::Any) &&
				(eligible & (1u << static_cast<unsigned int>(cached)));
		if (cached_valid)
			lua_pushinteger(L, cached);
		else
			lua_pushnil(L);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		const bool committed = context->activity_timing.jobChoiceCommitted(identity);
		lua_pushboolean(L, committed);
		if (committed && cached_valid &&
				context->tree == fm_village_brain::TreeKind::EarthCitizen &&
				(cached == static_cast<int>(fm_village_brain::JobCategory::Visit) ||
						cached == static_cast<int>(fm_village_brain::JobCategory::Other)))
			lua_pushboolean(
					L, cached == static_cast<int>(fm_village_brain::JobCategory::Visit));
		else
			lua_pushnil(L);
		return 5;
	}
	const bool threat_present = mob && (mob->getCurrentGoal() == "flee" ||
											   mob->getCurrentGoal() == "alarm_flee");
	const std::string_view status =
			mob ? mob->getTaskMovementStatus() : std::string_view{};
	const auto activity = fm_village_brain::make_snapshot(context->activity_tree, count,
			health, satiety, context->activity_timing.workLoad(identity),
			context->activity_timing.activityElapsed(
					identity, std::chrono::steady_clock::now()),
			context->activity_timing.current(identity), threat_present,
			status == "blocked" || status == "interrupted",
			mob ? mob->getHomeDistanceNormalized() : 0.0f, false, false);
	fm_mob_brain::SnapshotFor<fm_village_brain::JOB_OUTPUTS> snapshot;
	snapshot.inputs = activity.inputs;
	snapshot.eligible = eligible;
	const auto claim_rank = [](fm_village_brain::TreeKind tree, std::string_view kind) {
		return fm_village_core::claim_tree_priority(
				fm_village_brain::tree_name(tree), kind);
	};
	const std::string_view role = fm_village_brain::tree_name(context->tree);
	for (std::size_t i = 0; i < fm_village_brain::JOB_OUTPUTS; ++i)
		snapshot.base_scores[i] = fm_village_brain::job_category_base_score(
				context->tree, static_cast<fm_village_brain::JobCategory>(i), claim_rank);
	const int cached_category =
			identity.empty() ? -1 : context->activity_timing.jobCategory(identity);
	const int current_category =
			cached_category >= 0 &&
							cached_category <
									static_cast<int>(
											fm_village_brain::JobCategory::Any) &&
							(eligible &
									(1u << static_cast<unsigned int>(cached_category)))
					? cached_category
					: -1;
	int proposed = -1;
	const bool neural_valid = fm_mob_brain::selectNetwork<fm_village_brain::JOB_OUTPUTS>(
			context->job_model.parameters, snapshot, current_category,
			fm_village_brain::ACTIVITY_SWITCH_MARGIN, proposed);
	int selected = context->mode == fm_village_brain::Mode::Active && neural_valid
						   ? proposed
						   : -1;
	const bool committed =
			context->mode == fm_village_brain::Mode::Active && neural_valid;
	if (selected >= 0) {
		const auto category = static_cast<fm_village_brain::JobCategory>(selected);
		int dispatched = -1;
		fm_village_brain::tick_job_category_tree(
				context->tree, category, eligible, claim_rank, [&](auto leaf) {
					// Any is the job tree's explicit defer leaf. It reaches the
					// scheduler as no preference so the native claim policy can choose
					// among all currently eligible jobs.
					if (leaf != fm_village_brain::JobCategory::Any)
						dispatched = static_cast<int>(leaf);
					return true;
				});
		selected = dispatched;
	}
	if (!identity.empty())
		context->activity_timing.finishJobChoice(
				identity, now, committed ? selected : -1, committed);
	std::optional<bool> social_selected;
	if (committed && context->tree == fm_village_brain::TreeKind::EarthCitizen) {
		if (selected == static_cast<int>(fm_village_brain::JobCategory::Visit))
			social_selected = true;
		else if (selected == static_cast<int>(fm_village_brain::JobCategory::Other))
			social_selected = false;
		else if (selected < 0 &&
				 proposed == static_cast<int>(fm_village_brain::JobCategory::Any))
			social_selected = true;
	}
	if (mob && mob->isLogSelected(FmMobTraceFamily::Brain) && tracestream &&
			context->activity_timing.shouldReport(
					identity, std::chrono::steady_clock::now(), neural_valid) &&
			fm_mob_trace_reserve_brain_capture()) {
		tracestream
				<< "[fm_mob] event=npc_job_brain_decision schema=fvn2 tree=" << role
				<< " guid=" << identity << " activity_model_id="
				<< (context->has_activity_model ? context->model.network.id : 0)
				<< " job_model_id=" << context->job_model.id << " mode="
				<< (context->mode == fm_village_brain::Mode::Active ? "active" : "shadow")
				<< " committed=" << (committed ? 1 : 0) << " social_selected="
				<< (social_selected ? (*social_selected ? 1 : 0) : -1) << " preference="
				<< (selected >= 0 ? fm_village_brain::job_category_name(
											static_cast<fm_village_brain::JobCategory>(
													selected))
								  : "none")
				<< " current="
				<< (current_category >= 0
								   ? fm_village_brain::job_category_name(
											 static_cast<fm_village_brain::JobCategory>(
													 current_category))
								   : "none")
				<< " proposed="
				<< (neural_valid ? fm_village_brain::job_category_name(
										   static_cast<fm_village_brain::JobCategory>(
												   proposed))
								 : "none")
				<< " eligible=" << eligible << " inputs=";
		for (const auto value : snapshot.inputs)
			tracestream << value << ',';
		tracestream << " scores=";
		for (const auto value : snapshot.base_scores)
			tracestream << value << ',';
		tracestream << std::endl;
	}
	if (selected >= 0 && selected != static_cast<int>(fm_village_brain::JobCategory::Any))
		lua_pushinteger(L, selected);
	else
		lua_pushnil(L);
	if (neural_valid)
		lua_pushinteger(L, proposed);
	else
		lua_pushnil(L);
	lua_pushboolean(L, true);
	lua_pushboolean(L, committed);
	if (social_selected)
		lua_pushboolean(L, *social_selected);
	else
		lua_pushnil(L);
	return 5;
}
