// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_queries_common.h"

int ModApiFmMob::l_dispatch_native_mob_track_step(lua_State *L)
{
	auto *step = testFmMobTrackStep(L, lua_upvalueindex(1));
	if (!step)
		return 0;
	const double dtime = lua_tonumber(L, 1);
	if (!std::isfinite(dtime) || dtime < 0.0)
		return 0;
	step->elapsed += std::min(dtime, 1.0);
	if (!std::isfinite(step->elapsed)) {
		step->elapsed = 0.0;
		return 0;
	}
	if (step->elapsed < 1.0)
		return 0;
	step->elapsed = 0.0;
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	lua_settop(L, 0);
	lua_pushnil(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, step->context_ref);
	lua_pushinteger(L, env ? env->getGameTime() : 0);
	lua_pushlstring(L, step->snow_texture.data(), step->snow_texture.size());
	lua_pushlstring(L, step->den_texture.data(), step->den_texture.size());
	std::string failure;
	try {
		const int results = l_get_native_mobs_for_tracks(L);
		if (results < 1 || !lua_toboolean(L, -1))
			failure = "native update returned false";
	} catch (const std::exception &error) {
		failure = error.what();
	} catch (...) {
		failure = "unknown native error";
	}
	lua_settop(L, 0);
	if (!failure.empty()) {
		const std::string message =
				std::string("[freeminer_mobs] native mob track update failed: ") +
				failure;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "log");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushliteral(L, "error");
			lua_pushlstring(L, message.data(), message.size());
			if (lua_pcall(L, 2, 0, 0) != 0)
				lua_pop(L, 1);
		} else {
			lua_pop(L, 1);
		}
		return 0;
	}
	return 0;
}

fm_mob_climate::Context *fm_mob_climate::testContext(lua_State *L, int index)
{
	if (!lua_isuserdata(L, index) || !lua_getmetatable(L, index))
		return nullptr;
	luaL_getmetatable(L, CONTEXT_METATABLE);
	const bool matches = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return matches ? static_cast<Context *>(lua_touserdata(L, index)) : nullptr;
}

fm_mob_climate::Result fm_mob_climate::sample(ServerEnvironment &env,
		const std::array<double, 3> &position, bool need_heat, bool need_humidity,
		const std::optional<std::array<double, 6>> &collision_box, bool swims_in_lava,
		const Limits &limits, Context *context)
{
	Result result;
	std::optional<double> heat;
	std::optional<double> humidity;
	if (need_heat || need_humidity) {
		const v3opos_t world_position(
				position[0] * BS, position[1] * BS, position[2] * BS);
		if (std::abs(world_position.X) <= fm_mob_limits::max_position_world &&
				std::abs(world_position.Y) <= fm_mob_limits::max_position_world &&
				std::abs(world_position.Z) <= fm_mob_limits::max_position_world) {
			const v3pos_t node_pos = oposToPos(world_position, BS);
			const auto cache_axis = [](double value) {
				return static_cast<pos_t>(std::floor(value / MAP_BLOCKSIZE));
			};
			const auto key = std::make_tuple(cache_axis(position[0]),
					cache_axis(position[1]), cache_axis(position[2]));
			Sample *cached = nullptr;
			if (context) {
				auto found = context->samples.find(key);
				if (found == context->samples.end() && context->samples.size() < 1024)
					found = context->samples.emplace(key, Sample{}).first;
				if (found != context->samples.end())
					cached = &found->second;
			}
			const bool sample_heat = need_heat && (!cached || !cached->heat_sampled);
			const bool sample_humidity =
					need_humidity && (!cached || !cached->humidity_sampled);
			if (sample_heat || sample_humidity) {
				const auto block = env.getServerMap().getBlock(
						nodeBlockPosition(node_pos), false, true);
				if (block && sample_heat) {
					const auto value = env.getServerMap().updateBlockHeat(
							&env, node_pos, block.get(), nullptr, true);
					if (block->heat_last_update.load())
						heat = value;
				}
				if (block && sample_humidity) {
					const auto value = env.getServerMap().updateBlockHumidity(
							&env, node_pos, block.get(), nullptr, true);
					if (block->humidity_last_update.load())
						humidity = value;
				}
				if (cached && sample_heat) {
					cached->heat = heat;
					cached->heat_sampled = true;
				}
				if (cached && sample_humidity) {
					cached->humidity = humidity;
					cached->humidity_sampled = true;
				}
			}
			if (cached) {
				if (need_heat && cached->heat_sampled)
					heat = cached->heat;
				if (need_humidity && cached->humidity_sampled)
					humidity = cached->humidity;
			}
		}
	}
	std::optional<SpawnLiquidSample> liquid;
	if (collision_box && (!need_heat || heat.has_value())) {
		liquid = sampleSpawnLiquid(env.getMap(), env.getGameDef()->ndef(),
				position.data(), collision_box->data(), swims_in_lava);
	}
	const double configured_offset = limits.configured_water_heat_offset;
	if (collision_box && liquid && liquid->first > 0 && std::isfinite(configured_offset))
		result.liquid_heat_adjustment = configured_offset + liquid->second;
	if (heat && std::isfinite(configured_offset)) {
		double value = *heat;
		if (collision_box) {
			if (!liquid || liquid->first == 0) {
				value = std::numeric_limits<double>::quiet_NaN();
			} else {
				value += configured_offset + liquid->second;
			}
		}
		if (std::isfinite(value))
			result.temperature = value;
	}
	result.humidity = humidity;
	if (limits.has_climate_limits) {
		const bool finite_temperature_limits =
				limits.temperature_limits_numeric &&
				std::isfinite(limits.minimum_temperature) &&
				std::isfinite(limits.maximum_temperature) &&
				std::isfinite(limits.water_heat_offset);
		const bool finite_humidity_limits = limits.humidity_limits_numeric &&
											std::isfinite(limits.minimum_humidity) &&
											std::isfinite(limits.maximum_humidity);
		if (!finite_temperature_limits) {
			result.temperature_allowed = false;
		} else if (heat && (!collision_box || liquid)) {
			double temperature = *heat;
			if (collision_box) {
				if (liquid->first == 0)
					result.temperature_allowed = false;
				else
					temperature += limits.water_heat_offset + liquid->second;
			}
			if (!result.temperature_allowed)
				result.temperature_allowed = std::isfinite(temperature) &&
											 temperature >= limits.minimum_temperature &&
											 temperature <= limits.maximum_temperature;
		}
		if (!finite_humidity_limits) {
			result.humidity_allowed = false;
		} else {
			const bool constrained =
					limits.minimum_humidity > 0.0 || limits.maximum_humidity < 100.0;
			result.humidity_allowed =
					!constrained || (humidity && std::isfinite(*humidity) &&
											*humidity >= limits.minimum_humidity &&
											*humidity <= limits.maximum_humidity);
		}
	}
	return result;
}

int ModApiFmMob::l_set_native_mob_task_target(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushboolean(L, false);
		return 1;
	}
	if (lua_isnil(L, 2)) {
		mob->cancelTaskMovement();
		lua_pushboolean(L, true);
		return 1;
	}
	const v3opos_t target = checkOposPos(L, 2);
	const float reach = luaL_optnumber(L, 3, 1.0);
	const bool valid = std::isfinite(target.X) && std::isfinite(target.Y) &&
					   std::isfinite(target.Z) &&
					   std::abs(target.X) <= fm_mob_limits::max_position_world &&
					   std::abs(target.Y) <= fm_mob_limits::max_position_world &&
					   std::abs(target.Z) <= fm_mob_limits::max_position_world;
	lua_pushboolean(L, valid && mob->startTaskMovement(target, reach));
	return 1;
}

int ModApiFmMob::l_set_native_mob_sleep_pose(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_pushboolean(L, mob->setSleepPose(lua_toboolean(L, 2) != 0));
	return 1;
}

int ModApiFmMob::l_get_native_mob_task_status(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushstring(L, mob->getTaskMovementStatus().c_str());
	return 1;
}

int ModApiFmMob::l_get_native_mob_position_limit(lua_State *L)
{
	lua_pushinteger(L, static_cast<lua_Integer>(fm_mob_limits::max_position_nodes));
	return 1;
}

// Rank the already eligible and route-checked jobs in their original order.
int ModApiFmMob::l_native_mob_select_job(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	struct Candidate
	{
		double priority, id;
		std::optional<double> distance, dig_time, route;
		bool reachable, preferred;
		double tier;
	};
	auto number = [&](int table, const char *key) -> std::optional<double> {
		lua_getfield(L, table, key);
		std::optional<double> result;
		if (lua_type(L, -1) == LUA_TNUMBER)
			result = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return result;
	};
	if (!lua_isnoneornil(L, 2) && !lua_istable(L, 2))
		return luaL_error(L, "invalid route results");
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	const bool has_cargo = lua_toboolean(L, 5);
	auto routeCost = [&](int table) -> std::optional<double> {
		auto index = number(table, "route_index");
		if (!index || !lua_istable(L, 2) || !std::isfinite(*index) || *index < 1 ||
				*index > 4 || std::floor(*index) != *index)
			return std::nullopt;
		lua_rawgeti(L, 2, static_cast<int>(*index));
		std::optional<double> cost;
		if (lua_type(L, -1) == LUA_TNUMBER)
			cost = lua_tonumber(L, -1);
		lua_pop(L, 1);
		return cost;
	};
	auto validRoute = [](const std::optional<double> &cost) {
		return cost && *cost >= 0 && *cost <= 4096 && std::floor(*cost) == *cost;
	};
	std::optional<Candidate> best;
	std::size_t best_index = 0;
	const auto count = lua_objlen(L, 1);
	bool has_reachable = false;
	bool cargo_has_work = false;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		if (!lua_istable(L, -1))
			return luaL_error(L, "invalid job candidate");
		lua_getfield(L, -1, "available");
		const bool available = lua_toboolean(L, -1);
		lua_pop(L, 1);
		const auto cost = available ? routeCost(lua_gettop(L)) : std::nullopt;
		if (has_cargo && available) {
			lua_getfield(L, -1, "job");
			if (!lua_istable(L, -1))
				return luaL_error(L, "invalid candidate job");
			lua_getfield(L, -1, "kind");
			cargo_has_work = cargo_has_work ||
							 (lua_type(L, -1) != LUA_TSTRING ||
									 std::string_view(lua_tostring(L, -1)) != "deliver");
			lua_pop(L, 2);
		}
		lua_pop(L, 1);
		if (validRoute(cost))
			has_reachable = true;
		if (has_reachable && (!has_cargo || cargo_has_work))
			break;
	}
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		if (!lua_istable(L, -1))
			return luaL_error(L, "invalid job candidate");
		const int table = lua_gettop(L);
		lua_getfield(L, table, "available");
		const bool available = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!available) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, table, "job");
		if (!lua_istable(L, -1))
			return luaL_error(L, "invalid candidate job");
		const int job = lua_gettop(L);
		auto priority = number(job, "priority");
		auto id = number(job, "id");
		if (!priority || !id)
			return luaL_error(L, "invalid job ranking fields");
		lua_getfield(L, job, "id");
		lua_gettable(L, 3);
		if (lua_toboolean(L, -1)) {
			if (lua_type(L, -1) != LUA_TNUMBER)
				return luaL_error(L, "invalid inherited priority");
			*priority = lua_tonumber(L, -1);
		}
		lua_pop(L, 1);
		lua_getfield(L, job, "kind");
		const bool delivery = lua_type(L, -1) == LUA_TSTRING &&
							  std::string_view(lua_tostring(L, -1)) == "deliver";
		lua_pop(L, 1);
		if (delivery && has_cargo && !cargo_has_work)
			*priority = std::max(*priority, *number(job, "priority") + 50);
		lua_getfield(L, job, "role");
		lua_getfield(L, 4, "role");
		const bool preferred = lua_equal(L, -1, -2);
		lua_pop(L, 3);
		const auto cost = routeCost(table);
		const bool reachable = cost && *cost >= 0;
		const double tier = has_reachable && cost && *cost == -1 ? 2 : 0;
		Candidate current{*priority, *id, number(table, "distance"),
				number(table, "gather_dig_time"), validRoute(cost) ? cost : std::nullopt,
				reachable, preferred, tier};
		lua_pop(L, 1);
		bool better = !best || current.tier < best->tier;
		if (best && current.tier == best->tier) {
			const bool equal_route = current.route == best->route;
			const bool equal_distance = current.distance == best->distance;
			const bool dig_equal = !current.dig_time || !best->dig_time ||
								   current.dig_time == best->dig_time;
			if (current.priority != best->priority) {
				better = current.priority > best->priority;
			} else if (current.reachable && !best->reachable) {
				better = true;
			} else if (current.reachable && best->reachable && current.route &&
					   (!best->route || *current.route < *best->route)) {
				better = true;
			} else if (current.reachable == best->reachable && equal_route) {
				better = current.distance && best->distance &&
						 *current.distance < *best->distance;
				if (equal_distance) {
					better =
							(current.dig_time && best->dig_time &&
									*current.dig_time < *best->dig_time) ||
							(dig_equal && ((current.preferred && !best->preferred) ||
												  (current.preferred == best->preferred &&
														  current.id < best->id)));
				}
			}
		}
		if (better) {
			best = current;
			best_index = i;
		}
	}
	if (best_index)
		lua_pushinteger(L, best_index);
	else
		lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_has_ground_path(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		return 2;
	}
	const v3pos_t start = check_v3pos(L, 1);
	const v3pos_t goal = check_v3pos(L, 2);
	const lua_Integer max_jump = luaL_optinteger(L, 3, 1);
	const lua_Integer max_drop = luaL_optinteger(L, 4, 1);
	const lua_Integer clearance = luaL_optinteger(L, 5, 2);
	if (max_jump < 0 || max_jump > 4 || max_drop < 0 || max_drop > 4 || clearance < 1 ||
			clearance > 8) {
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		return 2;
	}
	const auto path = fm_mob_find_ground_path(env->getMap(), getGameDef(L)->ndef(), start,
			goal, static_cast<unsigned int>(max_jump),
			static_cast<unsigned int>(max_drop), {}, {}, 0.0f, {},
			static_cast<unsigned int>(clearance));
	lua_pushboolean(L, !path.empty());
	lua_pushinteger(L, static_cast<lua_Integer>(path.size()));
	return 2;
}

// Reuse one loaded-terrain capture while retaining per-target path search bounds.
int ModApiFmMob::l_native_mob_has_ground_paths(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t start = check_v3pos(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 2);
	const lua_Integer max_jump = luaL_optinteger(L, 3, 1);
	const lua_Integer max_drop = luaL_optinteger(L, 4, 1);
	const lua_Integer clearance = luaL_optinteger(L, 6, 2);
	if (count == 0 || count > 16 || max_jump < 0 || max_jump > 4 || max_drop < 0 ||
			max_drop > 4 || clearance < 1 || clearance > 8) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<v3pos_t> targets;
	targets.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		targets.push_back(check_v3pos(L, -1));
		lua_pop(L, 1);
	}
	const auto routes = fm_mob_find_ground_paths(env->getMap(), getGameDef(L)->ndef(),
			start, targets, static_cast<unsigned int>(max_jump),
			static_cast<unsigned int>(max_drop), lua_toboolean(L, 5) != 0,
			static_cast<unsigned int>(clearance));
	if (!routes) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, routes->size(), 0);
	for (std::size_t i = 0; i < routes->size(); ++i) {
		lua_pushboolean(L, (*routes)[i]);
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_ground_path_costs_sync(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t start = check_v3pos(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 2);
	const lua_Integer max_jump = luaL_optinteger(L, 3, 1);
	const lua_Integer max_drop = luaL_optinteger(L, 4, 2);
	const lua_Integer clearance = luaL_optinteger(L, 5, 2);
	if (count == 0 || count > 16 || max_jump < 0 || max_jump > 4 || max_drop < 0 ||
			max_drop > 24 || clearance < 1 || clearance > 8) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<v3pos_t> targets;
	targets.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		targets.push_back(check_v3pos(L, -1));
		lua_pop(L, 1);
	}
	const auto costs = fm_mob_find_ground_path_costs(env->getMap(), getGameDef(L)->ndef(),
			start, targets, static_cast<unsigned int>(max_jump),
			static_cast<unsigned int>(max_drop), static_cast<unsigned int>(clearance));
	if (!costs) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, costs->size(), 0);
	for (std::size_t i = 0; i < costs->size(); ++i) {
		lua_pushinteger(L, (*costs)[i]);
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

// Reuse one loaded-terrain capture while testing ordered starts to one goal.
int ModApiFmMob::l_native_mob_has_ground_paths_to(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	const v3pos_t goal = check_v3pos(L, 2);
	const lua_Integer max_jump = luaL_optinteger(L, 3, 1);
	const lua_Integer max_drop = luaL_optinteger(L, 4, 1);
	const lua_Integer clearance = luaL_optinteger(L, 6, 2);
	if (count == 0 || count > 16 || max_jump < 0 || max_jump > 4 || max_drop < 0 ||
			max_drop > 4 || clearance < 1 || clearance > 8) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<v3pos_t> starts;
	starts.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		starts.push_back(check_v3pos(L, -1));
		lua_pop(L, 1);
	}
	const auto routes = fm_mob_find_ground_paths_to(env->getMap(), getGameDef(L)->ndef(),
			starts, goal, static_cast<unsigned int>(max_jump),
			static_cast<unsigned int>(max_drop), lua_toboolean(L, 5) != 0,
			static_cast<unsigned int>(clearance));
	if (!routes) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, routes->size(), 0);
	for (std::size_t i = 0; i < routes->size(); ++i) {
		lua_pushboolean(L, (*routes)[i]);
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}

// Select the first reachable entry across bounded batches. With origins=true,
// each entry is tested as a start toward anchor; otherwise anchor is the start.
int ModApiFmMob::l_native_mob_first_reachable_position(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	const v3pos_t anchor = check_v3pos(L, 2);
	const bool origins = lua_toboolean(L, 3) != 0;
	const lua_Integer max_jump = luaL_optinteger(L, 4, 1);
	const lua_Integer max_drop = luaL_optinteger(L, 5, 1);
	const lua_Integer clearance = luaL_optinteger(L, 6, 2);
	if (count == 0 || count > 512 || max_jump < 0 || max_jump > 4 || max_drop < 0 ||
			max_drop > 4 || clearance < 1 || clearance > 8) {
		lua_pushnil(L);
		return 1;
	}
	std::vector<v3pos_t> candidates;
	candidates.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		candidates.push_back(check_v3pos(L, -1));
		lua_pop(L, 1);
	}
	for (std::size_t first = 0; first < count; first += 16) {
		const std::size_t last = std::min(count, first + 16);
		const std::vector<v3pos_t> batch(
				candidates.begin() + first, candidates.begin() + last);
		const auto reachable =
				origins ? fm_mob_find_ground_paths_to(env->getMap(),
								  getGameDef(L)->ndef(), batch, anchor,
								  static_cast<unsigned int>(max_jump),
								  static_cast<unsigned int>(max_drop), true,
								  static_cast<unsigned int>(clearance))
						: fm_mob_find_ground_paths(env->getMap(), getGameDef(L)->ndef(),
								  anchor, batch, static_cast<unsigned int>(max_jump),
								  static_cast<unsigned int>(max_drop), true,
								  static_cast<unsigned int>(clearance));
		if (!reachable || reachable->empty()) {
			lua_pushnil(L);
			return 1;
		}
		for (std::size_t i = 0; i < reachable->size(); ++i) {
			if ((*reachable)[i]) {
				lua_pushinteger(L, static_cast<lua_Integer>(first + i + 1));
				return 1;
			}
		}
		if (reachable->size() != batch.size()) {
			lua_pushnil(L);
			return 1;
		}
	}
	lua_pushnil(L);
	return 1;
}

// Batch bounded ground-route costs for Lua task selectors. Terrain is captured
// on the server thread and only immutable snapshot data reaches workers.
int ModApiFmMob::l_native_mob_ground_path_costs(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		lua_pushliteral(L, "no_server_environment");
		return 2;
	}
	if (lua_isnumber(L, 1)) {
		const auto request = static_cast<std::uint64_t>(lua_tointeger(L, 1));
		std::vector<std::int64_t> costs;
		const auto status =
				env->getMobEnvironment().pollLuaMobGroundRouteCosts(request, &costs);
		if (status == FmMobEnvironment::LuaMobRoutePoll::Pending) {
			lua_pushnil(L);
			lua_pushliteral(L, "pending");
			return 2;
		}
		if (status != FmMobEnvironment::LuaMobRoutePoll::Ready &&
				status != FmMobEnvironment::LuaMobRoutePoll::Partial) {
			lua_pushnil(L);
			const char *status_name = "missing";
			if (status == FmMobEnvironment::LuaMobRoutePoll::Stale)
				status_name = "stale";
			else if (status == FmMobEnvironment::LuaMobRoutePoll::Failed)
				status_name = "failed";
			lua_pushstring(L, status_name);
			return 2;
		}
		lua_createtable(L, costs.size(), 0);
		for (std::size_t i = 0; i < costs.size(); ++i) {
			lua_pushinteger(L, costs[i]);
			lua_rawseti(L, -2, i + 1);
		}
		return 1;
	}
	const v3pos_t start = check_v3pos(L, 1);
	luaL_checktype(L, 2, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 2);
	const lua_Integer max_jump = luaL_optinteger(L, 3, 1);
	const lua_Integer max_drop = luaL_optinteger(L, 4, 2);
	if (count == 0 || count > 16 || max_jump < 0 || max_jump > 4 || max_drop < 0 ||
			max_drop > 24)
		throw LuaError(
				"native_mob_ground_path_costs: invalid targets or movement bounds");
	std::vector<v3pos_t> targets;
	targets.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		targets.push_back(check_v3pos(L, -1));
		lua_pop(L, 1);
	}
	const std::uint64_t request = env->getMobEnvironment().submitLuaMobGroundRouteCosts(
			start, targets, static_cast<unsigned int>(max_jump),
			static_cast<unsigned int>(max_drop));
	if (!request) {
		lua_pushnil(L);
		lua_pushliteral(L, "rejected");
		return 2;
	}
	lua_pushinteger(L, static_cast<lua_Integer>(request));
	return 1;
}

int ModApiFmMob::l_native_mob_cancel_ground_path_costs(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const lua_Integer request = luaL_checkinteger(L, 1);
	lua_pushboolean(
			L, request > 0 && env->getMobEnvironment().cancelLuaMobGroundRouteCosts(
									  static_cast<std::uint64_t>(request)));
	return 1;
}

// Small recovery query for callers that only need stable identity and home.
// Keep this separate from the diagnostic table, which also builds genome,
// goal, survival, and breeding sub-tables.
int ModApiFmMob::l_get_native_mob_identity(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	if (!mob || mob->isGone()) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, 3);
	const int result = lua_gettop(L);
	const std::string name = mob->getName();
	lua_pushlstring(L, name.data(), name.size());
	lua_setfield(L, result, "name");
	const std::string guid = mob->getGUID();
	lua_pushlstring(L, guid.data(), guid.size());
	lua_setfield(L, result, "guid");
	const std::string &legacy_source_guid = mob->getLegacySourceGUID();
	if (!legacy_source_guid.empty()) {
		lua_pushlstring(L, legacy_source_guid.data(), legacy_source_guid.size());
		lua_setfield(L, result, "legacy_source_guid");
	}
	push_v3pos(L, mob->getHomePosition());
	lua_setfield(L, result, "home");
	return 1;
}

// Batched, indexed discovery for the one-second snow-track sampler. Refresh the
// persisted population cache once for all connected players, then return only
// nearby active wildlife and the fields that sampler consumes.
int ModApiFmMob::l_native_mob_track_context(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(FmMobTrackContext));
	new (storage) FmMobTrackContext();
	if (luaL_newmetatable(L, FM_MOB_TRACK_CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcFmMobTrackContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_register_native_mob_track_step(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TUSERDATA);
	if (!testFmMobTrackContext(L, 1) || lua_type(L, 2) != LUA_TSTRING ||
			lua_type(L, 3) != LUA_TSTRING) {
		lua_pushboolean(L, false);
		return 1;
	}
	size_t snow_length = 0, den_length = 0;
	const char *snow = lua_tolstring(L, 2, &snow_length);
	const char *den = lua_tolstring(L, 3, &den_length);
	const int base = lua_gettop(L);
	void *storage = lua_newuserdata(L, sizeof(FmMobTrackStep));
	auto *step = new (storage) FmMobTrackStep(L);
	lua_pushvalue(L, 1);
	step->context_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	step->snow_texture.assign(snow, snow_length);
	step->den_texture.assign(den, den_length);
	if (luaL_newmetatable(L, FM_MOB_TRACK_STEP_METATABLE)) {
		lua_pushcfunction(L, gcFmMobTrackStep);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, l_dispatch_native_mob_track_step, 1);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "register_globalstep");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_settop(L, base);
		lua_pushboolean(L, false);
		return 1;
	}
	lua_insert(L, -2);
	if (lua_pcall(L, 1, 0, 0) != 0)
		return lua_error(L);
	lua_settop(L, base);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_initialize_native_mob_tracks(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TSTRING);
	luaL_checktype(L, 2, LUA_TSTRING);
	l_native_mob_track_context(L);
	lua_insert(L, 1);
	return l_register_native_mob_track_step(L);
}

int ModApiFmMob::l_native_mob_spawn_climate_context(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(fm_mob_climate::Context));
	new (storage) fm_mob_climate::Context();
	if (luaL_newmetatable(L, fm_mob_climate::CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcFmMobSpawnClimateContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}
