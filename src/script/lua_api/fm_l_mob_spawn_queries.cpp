// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_spawn_queries_common.h"

int ModApiFmMob::l_native_mob_spawn_context(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env || !lua_istable(L, 1) || !lua_istable(L, 2) || !lua_istable(L, 5)) {
		lua_pushnil(L);
		return 1;
	}
	const lua_Number min_player_distance = luaL_checknumber(L, 3);
	const lua_Number max_player_distance = luaL_checknumber(L, 4);
	if (!std::isfinite(min_player_distance) || !std::isfinite(max_player_distance)) {
		lua_pushnil(L);
		return 1;
	}
	const auto readRuleNumber = [L](const char *field, double fallback) {
		lua_getfield(L, 5, field);
		const double value =
				lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : fallback;
		lua_pop(L, 1);
		return value;
	};
	const double max_per_region = readRuleNumber("max_per_region", 0.0);
	const double region_radius = readRuleNumber("region_radius", 0.0);
	if (!std::isfinite(max_per_region) || !std::isfinite(region_radius) ||
			max_per_region < 0.0 || region_radius < 0.0) {
		lua_pushnil(L);
		return 1;
	}
	FmMobSpawnContext::RuleGates rule_gates;
	if (!readSpawnRuleGates(L, 5, rule_gates)) {
		lua_pushnil(L);
		return 1;
	}
	FmMobSpawnContext context;
	const std::size_t selector_count = lua_objlen(L, 1);
	context.selectors.reserve(selector_count);
	context.players.reserve(lua_objlen(L, 2));
	for (std::size_t i = 1; i <= selector_count; ++i) {
		lua_rawgeti(L, 1, i);
		if (lua_type(L, -1) != LUA_TSTRING) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const std::string selector(lua_tostring(L, -1));
		FmMobSpawnContext::Selector compiled;
		compiled.name = selector;
		if (selector.compare(0, 6, "group:") == 0) {
			compiled.has_group = true;
			compiled.group = selector.substr(6);
		}
		context.selectors.push_back(std::move(compiled));
		lua_pop(L, 1);
	}
	if (!readSpawnPlayerPositions(L, 2, context.players)) {
		lua_pushnil(L);
		return 1;
	}
	context.min_player_distance = min_player_distance;
	context.max_player_distance = max_player_distance;
	context.max_per_region = max_per_region;
	context.region_radius = region_radius;
	context.daynight_ratio = time_to_daynight_ratio(env->getTimeOfDay(), true);
	context.rule_gates = rule_gates;
	if (!pushRegisteredNativeMobDefinition(L, 8)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	const int definition = lua_gettop(L);
	if (!readSpawnMobRuntimeOptions(L, definition, context)) {
		lua_pop(L, 1);
		lua_pushnil(L);
		return 1;
	}
	lua_pop(L, 1);
	if (lua_istable(L, 6)) {
		lua_getfield(L, 6, "x");
		const lua_Number center_x = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, 6, "z");
		const lua_Number center_z = lua_tonumber(L, -1);
		lua_pop(L, 1);
		const lua_Number band_width = luaL_optnumber(L, 7, 0.0);
		if (!std::isfinite(center_x) || !std::isfinite(center_z) ||
				!std::isfinite(band_width) || band_width <= 0.0) {
			lua_pushnil(L);
			return 1;
		}
		context.has_progression_center = true;
		context.progression_center_x = center_x;
		context.progression_center_z = center_z;
		context.progression_band_width = band_width;
	}
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnContext));
	const bool swims = context.swims;
	new (storage) FmMobSpawnContext(std::move(context));
	if (luaL_newmetatable(L, FM_MOB_SPAWN_CONTEXT_METATABLE)) {
		lua_pushcfunction(L, gcFmMobSpawnContext);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	lua_pushboolean(L, swims);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_context_from_rule_context(lua_State *L)
{
	if (!lua_istable(L, 3) || (!lua_isnil(L, 4) && !lua_istable(L, 4))) {
		lua_pushnil(L);
		return 1;
	}
	if (!fmMobPushSpawnRule(L, 1, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const int rule = lua_gettop(L);
	lua_getfield(L, rule, "nodes");
	const int nodes = lua_gettop(L);
	lua_getfield(L, rule, "min_player_distance");
	const lua_Number min_distance = luaL_optnumber(L, -1, 0.0);
	lua_pop(L, 1);
	lua_getfield(L, rule, "max_player_distance");
	const lua_Number max_distance = luaL_optnumber(L, -1, 0.0);
	lua_pop(L, 1);
	lua_pushcfunction(L, l_native_mob_spawn_context);
	lua_pushvalue(L, nodes);
	lua_pushvalue(L, 3);
	lua_pushnumber(L, min_distance);
	lua_pushnumber(L, max_distance);
	lua_pushvalue(L, rule);
	lua_pushvalue(L, 4);
	lua_pushnumber(L, luaL_optnumber(L, 5, 0.0));
	lua_pushvalue(L, 2);
	if (lua_pcall(L, 8, 2, 0) != 0)
		return lua_error(L);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_context_refresh(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *context = testFmMobSpawnContext(L, 1);
	if (!env || !context || !readSpawnPlayerPositions(L, 2, context->players)) {
		lua_pushboolean(L, false);
		return 1;
	}
	// Mob properties are compiled when the context is created. The built-in
	// scheduler omits argument 4; callers that explicitly pass a definition
	// retain the dynamic refresh behavior of the original API.
	if (!lua_isnoneornil(L, 4)) {
		if (!pushRegisteredNativeMobDefinition(L, 4)) {
			lua_pushboolean(L, false);
			return 1;
		}
		const int definition = lua_gettop(L);
		if (!readSpawnMobRuntimeOptions(L, definition, *context)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_pop(L, 1);
	}
	if (lua_istable(L, 3)) {
		FmMobSpawnContext::RuleGates rule_gates;
		if (!readSpawnRuleGates(L, 3, rule_gates)) {
			lua_pushboolean(L, false);
			return 1;
		}
		context->rule_gates = rule_gates;
	}
	resetSpawnAttemptState(*context, *env);
	lua_pushboolean(L, true);
	lua_pushboolean(L, context->swims);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_attempt_impl(lua_State *L)
{
	const bool marker_transaction = lua_istable(L, 8) && lua_isnil(L, 9);
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			lua_type(L, 3) != LUA_TSTRING || !testFmMobSpawnContext(L, 5) ||
			!testFmMobSpawnSchedulerContext(L, 7) ||
			(!marker_transaction && (!lua_isfunction(L, 8) || !lua_isfunction(L, 9)))) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		return 6;
	}
	const int base_top = lua_gettop(L);
	const int context_index = 5;
	const int budget_index = 7;
	auto *budget = testFmMobSpawnSchedulerContext(L, budget_index);
	auto *context = testFmMobSpawnContext(L, context_index);
	const int before_insert_index = 8;
	const int after_insert_index = 9;
	std::size_t name_length = 0;
	const char *name = lua_tolstring(L, 3, &name_length);
	if (!name || name_length == 0 || name_length > 128) {
		lua_settop(L, base_top);
		lua_pushboolean(L, false);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		return 6;
	}
	const double min_distance = context->min_player_distance;
	const double max_distance = context->max_player_distance;
	const double region_limit = context->max_per_region;
	const double region_radius = context->region_radius;
	if (!std::isfinite(min_distance) || !std::isfinite(max_distance) ||
			min_distance < 0.0 || max_distance < min_distance ||
			!std::isfinite(region_limit) || !std::isfinite(region_radius) ||
			region_limit < 0.0 || region_radius < 0.0) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		return 6;
	}
	const bool has_block = lua_istable(L, 2);
	lua_Integer block_x = 0, block_y = 0, block_z = 0;
	if (has_block) {
		const auto read_block_axis = [L](const char *field, lua_Integer &value) {
			lua_getfield(L, 2, field);
			const lua_Number number = lua_tonumber(L, -1);
			const long double wide_number = number;
			const bool valid =
					lua_type(L, -1) == LUA_TNUMBER && std::isfinite(number) &&
					std::floor(number) == number &&
					wide_number >= static_cast<long double>(
										   std::numeric_limits<lua_Integer>::min()) &&
					wide_number <= static_cast<long double>(
										   std::numeric_limits<lua_Integer>::max());
			if (valid)
				value = static_cast<lua_Integer>(number);
			lua_pop(L, 1);
			return valid;
		};
		if (!read_block_axis("x", block_x) || !read_block_axis("y", block_y) ||
				!read_block_axis("z", block_z)) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "native_spawn_attempt_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, false);
			lua_pushnil(L);
			lua_pushboolean(L, true);
			return 6;
		}
	}
	const std::string species(name, name_length);
	double player_x = 0.0, player_y = 0.0, player_z = 0.0;
	const std::array<std::pair<const char *, double *>, 3> player_axes = {
			{{"x", &player_x}, {"y", &player_y}, {"z", &player_z}}};
	for (const auto &[field, value] : player_axes) {
		lua_getfield(L, 1, field);
		const bool valid =
				lua_type(L, -1) == LUA_TNUMBER && std::isfinite(lua_tonumber(L, -1));
		if (valid)
			*value = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!valid) {
			lua_pushboolean(L, false);
			lua_pushliteral(L, "native_spawn_attempt_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, false);
			lua_pushnil(L);
			lua_pushboolean(L, true);
			return 6;
		}
	}
	lua_Integer probes_used = budget->probes_used;
	const lua_Integer probes_limit = budget->probe_limit;
	if (probes_used < 0 || probes_limit < 0) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushnil(L);
		lua_pushboolean(L, true);
		return 6;
	}
	std::map<std::string, int> failure_counts;
	const auto recordFailure = [&failure_counts](
									   const char *reason) { ++failure_counts[reason]; };
	const auto randomValue = [](bool bounded, lua_Integer minimum, lua_Integer maximum,
									 lua_Number &value) {
		if (minimum < std::numeric_limits<int>::min() ||
				maximum > std::numeric_limits<int>::max() || minimum > maximum)
			return false;
		value = bounded ? myrand_range(
								  static_cast<int>(minimum), static_cast<int>(maximum))
						: myrand_float();
		return std::isfinite(value);
	};
	const auto pushPosition = [L](double x, double y, double z) {
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, x);
		lua_setfield(L, -2, "x");
		lua_pushnumber(L, y);
		lua_setfield(L, -2, "y");
		lua_pushnumber(L, z);
		lua_setfield(L, -2, "z");
	};
	bool marker_failure_continues = true;
	const auto runMarkerOperation = [&](const char *operation, int position_index,
											int guid_index) {
		if (!marker_transaction)
			return false;
		marker_failure_continues = true;
		const int operation_base = lua_gettop(L);
		lua_pushcfunction(L, ModApiFmMob::l_native_mob_spawn_marker_mutate_and_save);
		const char *fields[] = {"storage", "markers", "key"};
		for (const char *field : fields)
			lua_getfield(L, before_insert_index, field);
		lua_pushstring(L, operation);
		if (guid_index <= 0) {
			lua_pushvalue(L, position_index);
		} else {
			lua_createtable(L, 0, 4);
			for (const char *axis : {"x", "y", "z"}) {
				lua_getfield(L, position_index, axis);
				lua_setfield(L, -2, axis);
			}
			lua_pushvalue(L, guid_index);
			lua_setfield(L, -2, "guid");
		}
		lua_getfield(L, before_insert_index, "index");
		lua_getfield(L, before_insert_index, "save");
		const bool call_ok = lua_pcall(L, 7, 3, 0) == 0;
		const bool committed = call_ok && lua_toboolean(L, operation_base + 1);
		if (!committed) {
			lua_getfield(L, before_insert_index, "failed");
			if (lua_isfunction(L, -1)) {
				if (call_ok) {
					for (int i = 0; i < 3; ++i)
						lua_pushvalue(L, operation_base + 1 + i);
				} else {
					lua_pushboolean(L, false);
					lua_pushboolean(L, false);
					lua_pushliteral(L, "mutation_failed");
				}
				if (lua_pcall(L, 3, 1, 0) == 0)
					marker_failure_continues = lua_toboolean(L, -1);
				else {
					lua_pop(L, 1);
					marker_failure_continues = false;
				}
			} else {
				lua_pop(L, 1);
				marker_failure_continues = false;
			}
		}
		lua_settop(L, operation_base);
		return committed;
	};
	std::string terminal_reason;
	std::string population_detail;
	bool scheduler_stop = false;
	bool continue_group = true;
	bool spawned = false;
	constexpr int max_columns = 3;
	for (int column = 0; column < max_columns && !spawned && terminal_reason.empty();
			++column) {
		if (probes_used >= probes_limit) {
			terminal_reason = "cycle_probe_budget";
			budget->probe_exhausted = true;
			recordFailure("cycle_probe_budget");
			break;
		}
		++budget->probes_used;
		++probes_used;
		lua_Number x_value = 0.0, z_value = 0.0, random = 0.0;
		if (has_block) {
			if (!randomValue(true, 0, MAP_BLOCKSIZE - 1, random)) {
				terminal_reason = "native_spawn_attempt_unavailable";
				break;
			}
			x_value = static_cast<double>(block_x) * MAP_BLOCKSIZE + random;
			if (!randomValue(true, 0, MAP_BLOCKSIZE - 1, random)) {
				terminal_reason = "native_spawn_attempt_unavailable";
				break;
			}
			z_value = static_cast<double>(block_z) * MAP_BLOCKSIZE + random;
		} else {
			if (!randomValue(false, 0, 0, random)) {
				terminal_reason = "native_spawn_attempt_unavailable";
				break;
			}
			const double angle = random * 2.0 * std::acos(-1.0);
			if (!randomValue(false, 0, 0, random)) {
				terminal_reason = "native_spawn_attempt_unavailable";
				break;
			}
			const double distance = min_distance + random * (max_distance - min_distance);
			x_value = std::floor(player_x + std::cos(angle) * distance);
			z_value = std::floor(player_z + std::sin(angle) * distance);
		}
		const lua_Integer y_start =
				has_block ? block_y * MAP_BLOCKSIZE + MAP_BLOCKSIZE / 2
						  : static_cast<lua_Integer>(std::floor(player_y));
		lua_Number y_offset_number = 0.0;
		if (!randomValue(true, -8, 8, y_offset_number)) {
			terminal_reason = "native_spawn_attempt_unavailable";
			break;
		}
		const lua_Integer y_offset = static_cast<lua_Integer>(y_offset_number);
		int first_row = 0;
		while (first_row < 17 && !spawned && terminal_reason.empty()) {
			const int column_base = lua_gettop(L);
			lua_pushnumber(L, x_value);
			lua_pushnumber(L, z_value);
			lua_pushinteger(L, y_start);
			lua_pushvalue(L, context_index);
			lua_pushinteger(L, y_start);
			lua_pushvalue(L, 6);
			lua_pushinteger(L, y_offset);
			lua_pushboolean(L, false);
			lua_pushinteger(L, first_row);
			const int result_count =
					ModApiFmMob::l_native_mob_spawn_column_batch_impl(L, column_base);
			const int result_index = lua_gettop(L) - result_count + 1;
			const bool candidate = lua_type(L, result_index) == LUA_TNUMBER;
			const double mob_y = candidate ? lua_tonumber(L, result_index) : 0.0;
			const lua_Integer next_row =
					result_count > 1 && lua_isnumber(L, result_index + 1)
							? lua_tointeger(L, result_index + 1)
							: 17;
			lua_settop(L, base_top);
			if (!candidate) {
				first_row = 17;
				continue;
			}
			if (!std::isfinite(mob_y) || next_row <= first_row || next_row > 17) {
				recordFailure("native_column_unavailable");
				terminal_reason = "native_column_unavailable";
				break;
			}
			pushPosition(x_value, mob_y, z_value);
			const int mob_position_index = lua_gettop(L);
			bool marker_ready = false;
			if (marker_transaction) {
				marker_ready = runMarkerOperation("position", mob_position_index, 0);
			} else if (lua_isfunction(L, before_insert_index)) {
				lua_pushvalue(L, before_insert_index);
				lua_pushvalue(L, mob_position_index);
				marker_ready = lua_pcall(L, 1, 1, 0) == 0 && lua_toboolean(L, -1);
			}
			lua_settop(L, base_top);
			if (!marker_ready) {
				terminal_reason = "spawn_marker_storage";
				recordFailure("spawn_marker_storage");
				break;
			}
			bool insertion_ok = false;
			try {
				const v3opos_t insertion_position(x_value, mob_y, z_value);
				const std::string insertion_species(species);
				const FmMobNativeSpawnOptions insertion_options{
						true, region_limit, static_cast<float>(region_radius)};
				ModApiFmMob::l_add_native_mob_impl(L, 0, 0, 0, &insertion_options,
						&insertion_position, &insertion_species);
				insertion_ok = true;
			} catch (...) {
				lua_settop(L, base_top);
			}
			if (!insertion_ok) {
				recordFailure("insertion_exception");
				lua_settop(L, base_top);
				if (marker_transaction) {
					const int mob_position = lua_gettop(L) + 1;
					pushPosition(x_value, mob_y, z_value);
					if (!runMarkerOperation("forget", mob_position, 0))
						recordFailure("spawn_marker_callback");
				} else {
					lua_pushvalue(L, after_insert_index);
					pushPosition(x_value, mob_y, z_value);
					lua_pushboolean(L, false);
					lua_pushnil(L);
					lua_pushnil(L);
					if (lua_pcall(L, 4, 0, 0) != 0) {
						lua_pop(L, 1);
						recordFailure("spawn_marker_callback");
					}
				}
				lua_settop(L, base_top);
				first_row = static_cast<int>(next_row);
				continue;
			}
			const int insertion_index = lua_gettop(L) - 6;
			const bool inserted = !lua_isnil(L, insertion_index);
			const bool population_limited = lua_toboolean(L, insertion_index + 2);
			const bool stops_attempt = lua_toboolean(L, insertion_index + 3);
			const char *failure_text = lua_type(L, insertion_index + 1) == LUA_TSTRING
											   ? lua_tostring(L, insertion_index + 1)
											   : "commit_rejected";
			const std::string failure(failure_text);
			const bool stop_scheduler = lua_toboolean(L, insertion_index + 5);
			if (inserted) {
				if (marker_transaction) {
					const int mob_position = lua_gettop(L) + 1;
					pushPosition(x_value, mob_y, z_value);
					if (lua_type(L, insertion_index + 6) != LUA_TSTRING) {
						// Preserve the legacy callback behavior: an inserted mob with
						// no usable identity leaves its home reserved for recovery.
						marker_failure_continues = true;
						recordFailure("spawn_marker_identity");
						continue_group = true;
					} else if (!runMarkerOperation(
									   "guid", mob_position, insertion_index + 6)) {
						recordFailure("spawn_marker_callback");
						continue_group = marker_failure_continues;
					}
					lua_settop(L, insertion_index + 6);
				} else {
					lua_pushvalue(L, after_insert_index);
					pushPosition(x_value, mob_y, z_value);
					lua_pushboolean(L, true);
					lua_pushvalue(L, insertion_index);
					lua_pushvalue(L, insertion_index + 6);
					if (lua_pcall(L, 4, 1, 0) != 0) {
						lua_pop(L, 1);
						recordFailure("spawn_marker_callback");
					} else {
						continue_group =
								lua_type(L, -1) != LUA_TBOOLEAN || lua_toboolean(L, -1);
						lua_pop(L, 1);
					}
				}
				spawned = true;
			} else {
				if (marker_transaction) {
					const int mob_position = lua_gettop(L) + 1;
					pushPosition(x_value, mob_y, z_value);
					if (!runMarkerOperation("forget", mob_position, 0))
						recordFailure("spawn_marker_callback");
					lua_settop(L, insertion_index + 6);
				} else {
					lua_pushvalue(L, after_insert_index);
					pushPosition(x_value, mob_y, z_value);
					lua_pushboolean(L, false);
					lua_pushnil(L);
					lua_pushnil(L);
					if (lua_pcall(L, 4, 0, 0) != 0) {
						lua_pop(L, 1);
						recordFailure("spawn_marker_callback");
					}
				}
				if (population_limited) {
					recordFailure("population_limit");
					if (stops_attempt) {
						terminal_reason = "population_limit";
						scheduler_stop = stop_scheduler;
						if (lua_type(L, insertion_index + 4) == LUA_TSTRING)
							population_detail = lua_tostring(L, insertion_index + 4);
					}
				} else {
					recordFailure(failure == "insertion_exception" ? "insertion_exception"
																   : "commit_rejected");
				}
			}
			lua_settop(L, base_top);
			first_row = static_cast<int>(next_row);
		}
	}
	lua_pushboolean(L, spawned);
	if (spawned) {
		lua_pushnil(L);
		lua_pushnil(L);
	} else {
		lua_pushlstring(L, terminal_reason.data(), terminal_reason.size());
		if (population_detail.empty())
			lua_pushnil(L);
		else
			lua_pushlstring(L, population_detail.data(), population_detail.size());
	}
	lua_pushboolean(L, scheduler_stop);
	if (spawned || !terminal_reason.empty()) {
		lua_pushnil(L);
	} else {
		std::map<std::string, int> counts;
		for (const auto &[reason, count] : context->attempt_rejections)
			counts[reason] = count;
		for (const auto &[reason, count] : failure_counts)
			counts[reason] += count;
		std::string dominant = "no_candidate";
		int dominant_count = 0;
		for (const auto &[reason, count] : counts) {
			if (reason != "ground" &&
					(count > dominant_count ||
							(count == dominant_count && reason < dominant))) {
				dominant = reason;
				dominant_count = count;
			}
		}
		if (dominant_count == 0 && counts.count("ground") != 0)
			dominant = "ground";
		lua_pushlstring(L, dominant.data(), dominant.size());
	}
	lua_pushboolean(L, continue_group);
	return 6;
}

int ModApiFmMob::l_native_mob_spawn_attempt(lua_State *L)
{
	return l_native_mob_spawn_attempt_impl(L);
}

int ModApiFmMob::l_native_mob_spawn_attempt_group(lua_State *L)
{
	const bool marker_transaction = lua_istable(L, 9) && lua_isnil(L, 10);
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto *spawn_context = testFmMobSpawnContext(L, 5);
	if (!lua_istable(L, 1) || (!lua_isnil(L, 2) && !lua_istable(L, 2)) ||
			lua_type(L, 3) != LUA_TSTRING || (!lua_isnil(L, 4) && !lua_istable(L, 4)) ||
			!env || !spawn_context || !testFmMobSpawnSchedulerContext(L, 7) ||
			!lua_istable(L, 11) ||
			(!marker_transaction && (!lua_isfunction(L, 9) || !lua_isfunction(L, 10))) ||
			!lua_isuserdata(L, 12) ||
			(marker_transaction && (!lua_isuserdata(L, 13) || !lua_isuserdata(L, 14) ||
										   !lua_isstring(L, 15) || !lua_isnumber(L, 16) ||
										   !lua_istable(L, 17) || !lua_isnumber(L, 18) ||
										   !lua_isnumber(L, 19)))) {
		lua_pushinteger(L, 0);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		return 5;
	}
	lua_Integer member_limit = luaL_checkinteger(L, 8);
	if (member_limit == 0) {
		const auto selected_group_size = fmMobSelectSpawnGroupSize(L, 12, 3);
		if (!selected_group_size) {
			lua_pushinteger(L, 0);
			lua_pushliteral(L, "native_spawn_attempt_unavailable");
			lua_pushnil(L);
			lua_pushboolean(L, false);
			lua_pushinteger(L, 0);
			return 5;
		}
		member_limit = *selected_group_size;
	}
	if (member_limit < 1 || member_limit > 16) {
		lua_pushinteger(L, 0);
		lua_pushliteral(L, "native_spawn_attempt_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushinteger(L, 0);
		return 5;
	}
	const int base_top = lua_gettop(L);
	if (!readSpawnPlayerPositions(L, 11, spawn_context->players)) {
		lua_pushinteger(L, 0);
		lua_pushliteral(L, "native_spawn_context_unavailable");
		lua_pushnil(L);
		lua_pushboolean(L, false);
		lua_pushinteger(L, member_limit);
		return 5;
	}
	int spawned = 0;
	std::string terminal_reason;
	std::string population_detail;
	bool scheduler_stop = false;
	for (lua_Integer member = 0; member < member_limit; ++member) {
		resetSpawnAttemptState(*spawn_context, *env);

		for (int i = 1; i <= 3; ++i)
			lua_pushvalue(L, i);
		lua_pushnil(L);
		for (int i = 5; i <= 7; ++i)
			lua_pushvalue(L, i);
		lua_pushvalue(L, 9);
		lua_pushvalue(L, 10);
		lua_pushboolean(L, true);
		l_native_mob_spawn_attempt_impl(L);
		const int result = lua_gettop(L) - 5;
		const bool has_terminal_reason =
				lua_type(L, result + 1) == LUA_TSTRING && lua_objlen(L, result + 1) > 0;
		const bool has_dominant_rejection = lua_type(L, result + 4) == LUA_TSTRING;
		if (lua_type(L, result) != LUA_TBOOLEAN ||
				lua_type(L, result + 3) != LUA_TBOOLEAN ||
				(!lua_toboolean(L, result) && !has_terminal_reason &&
						!has_dominant_rejection && !lua_toboolean(L, result + 3))) {
			lua_settop(L, base_top);
			terminal_reason = "native_spawn_attempt_unavailable";
			break;
		}
		if (lua_toboolean(L, result)) {
			++spawned;
			const bool continue_group = lua_type(L, result + 5) != LUA_TBOOLEAN ||
										lua_toboolean(L, result + 5);
			lua_settop(L, base_top);
			if (!continue_group)
				break;
			continue;
		}
		const bool result_stops_scheduler = lua_toboolean(L, result + 3);
		const bool population_limit =
				lua_type(L, result + 1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, result + 1)) == "population_limit";
		if (lua_type(L, result + 1) == LUA_TSTRING && lua_objlen(L, result + 1) > 0 &&
				!population_limit) {
			terminal_reason = lua_tostring(L, result + 1);
		} else if (result_stops_scheduler) {
			terminal_reason = "population_limit";
		} else {
			if (has_dominant_rejection)
				terminal_reason = lua_tostring(L, result + 4);
			else
				terminal_reason = "no_candidate";
		}
		if (result_stops_scheduler && lua_type(L, result + 2) == LUA_TSTRING)
			population_detail = lua_tostring(L, result + 2);
		scheduler_stop = result_stops_scheduler;
		lua_settop(L, base_top);
		break;
	}
	bool transaction_handled = false;
	bool marker_finished = false;
	if (marker_transaction) {
		if (spawned > 0) {
			const int commit_base = lua_gettop(L);
			for (int index : {13, 14, 15, 16, 3, 17, 18, 19})
				lua_pushvalue(L, index);
			ModApiFmMob::l_native_mob_spawn_commit_group_impl(L, commit_base);
			marker_finished = lua_toboolean(L, -1);
			transaction_handled = true;
			lua_pop(L, 1);
		} else {
			const int abort_base = lua_gettop(L);
			for (int index : {13, 14, 15, 16})
				lua_pushvalue(L, index);
			lua_pushboolean(L, true);
			lua_pushboolean(L, true);
			ModApiFmMob::l_native_mob_spawn_abort_group_impl(L, abort_base);
			if (!lua_toboolean(L, -1)) {
				terminal_reason = "spawn_marker_abort";
				scheduler_stop = true;
			}
			transaction_handled = true;
			lua_pop(L, 1);
		}
	}
	lua_pushinteger(L, spawned);
	if (terminal_reason.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, terminal_reason.data(), terminal_reason.size());
	if (population_detail.empty())
		lua_pushnil(L);
	else
		lua_pushlstring(L, population_detail.data(), population_detail.size());
	lua_pushboolean(L, scheduler_stop);
	lua_pushinteger(L, member_limit);
	lua_pushboolean(L, transaction_handled);
	lua_pushboolean(L, marker_finished);
	return 7;
}
