// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_earth_anchor_selection_common.h"

int ModApiFmMob::l_native_earth_anchor_nearby_batches(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth anchor selection stack");
	const v3opos_t center = check_v3o(L, 1);
	const double requested =
			lua_isnumber(L, 2) ? lua_tonumber(L, 2) : luaL_checknumber(L, 10);
	const double cap =
			lua_toboolean(L, 4) ? luaL_checknumber(L, 4) : luaL_checknumber(L, 11);
	const double radius = std::max(0.0, std::min(requested, cap));
	luaL_checktype(L, 6, LUA_TTABLE);
	luaL_checktype(L, 7, LUA_TTABLE);
	luaL_checktype(L, 8, LUA_TFUNCTION);
	luaL_checktype(L, 9, LUA_TFUNCTION);
	const bool bounded = lua_type(L, 3) == LUA_TNUMBER;
	std::vector<Candidate> candidates;
	for (int i = 1, count = lua_objlen(L, 6); i <= count; ++i) {
		lua_rawgeti(L, 6, i);
		const int entry = lua_gettop(L);
		lua_getfield(L, entry, "key");
		size_t key_length;
		const char *key_data = luaL_checklstring(L, -1, &key_length);
		const std::string key(key_data, key_length);
		lua_pushvalue(L, -1);
		lua_gettable(L, 7);
		const bool loaded = lua_toboolean(L, -1);
		lua_pop(L, 2);
		if (!loaded) {
			lua_getfield(L, entry, "minp");
			const v3opos_t minp = check_v3o(L, -1);
			lua_pop(L, 1);
			lua_getfield(L, entry, "maxp");
			const v3opos_t maxp = check_v3o(L, -1);
			lua_pop(L, 1);
			const double dx = std::max({static_cast<double>(minp.X - center.X), 0.0,
					static_cast<double>(center.X - maxp.X)});
			const double dz = std::max({static_cast<double>(minp.Z - center.Z), 0.0,
					static_cast<double>(center.Z - maxp.Z)});
			const double distance2 = dx * dx + dz * dz;
			if (distance2 <= (radius + 32) * (radius + 32)) {
				if (bounded) {
					candidates.push_back({i, key, distance2});
				} else {
					lua_pushvalue(L, 8);
					lua_pushvalue(L, entry);
					lua_call(L, 1, 1);
					const bool accepted = lua_toboolean(L, -1);
					lua_pop(L, 1);
					if (!accepted) {
						lua_pushvalue(L, 9);
						lua_pushlstring(L, key.data(), key.size());
						lua_call(L, 1, 0);
					}
				}
			}
		}
		lua_pop(L, 1);
	}
	if (!bounded)
		return 0;
	if (bounded) {
		const auto nearer = [](const Candidate &a, const Candidate &b) {
			return a.distance2 != b.distance2 ? a.distance2 < b.distance2 : a.key < b.key;
		};
		std::sort(candidates.begin(), candidates.end(), nearer);
		double target = candidates.size();
		const double limit = lua_tonumber(L, 3);
		if (limit >= 0)
			target = std::min(target, limit);
		std::vector<Candidate> selected;
		std::vector<bool> used(candidates.size(), false);
		if (lua_type(L, 5) == LUA_TNUMBER && lua_tonumber(L, 5) > 0 && target > 0) {
			const double band_size = std::max(32.0, lua_tonumber(L, 5) / 8);
			const double per_band = std::ceil(target / 8);
			for (int band = 0; band < 8; ++band) {
				const double lower = band * band_size, upper = (band + 1) * band_size;
				int band_count = 0;
				for (size_t i = 0; i < candidates.size(); ++i) {
					if (band_count >= per_band || selected.size() >= target)
						break;
					if (candidates[i].distance2 >= lower * lower &&
							candidates[i].distance2 < upper * upper) {
						selected.push_back(candidates[i]);
						used[i] = true;
						++band_count;
					}
				}
			}
		}
		for (size_t i = 0; i < candidates.size() && selected.size() < target; ++i)
			if (!used[i])
				selected.push_back(candidates[i]);
		std::sort(selected.begin(), selected.end(), nearer);
		candidates.swap(selected);
	}
	std::vector<std::string> failed;
	for (const Candidate &candidate : candidates) {
		lua_pushvalue(L, 8);
		lua_rawgeti(L, 6, candidate.index);
		lua_call(L, 1, 1);
		const bool loaded = lua_toboolean(L, -1);
		lua_pop(L, 1);
		if (!loaded) {
			if (bounded) {
				failed.push_back(candidate.key);
			} else {
				lua_pushvalue(L, 9);
				lua_pushlstring(L, candidate.key.data(), candidate.key.size());
				lua_call(L, 1, 0);
			}
		}
	}
	for (const std::string &key : failed) {
		lua_pushvalue(L, 9);
		lua_pushlstring(L, key.data(), key.size());
		lua_call(L, 1, 0);
	}
	return 0;
}

int ModApiFmMob::l_native_earth_anchor_nearby_query(lua_State *L)
{
	luaL_checkstack(L, 24, "Earth anchor nearby query stack");
	const v3opos_t center = check_v3o(L, 1);
	const lua_Integer kind = luaL_checkinteger(L, 2);
	const double requested_radius = luaL_optnumber(L, 3, 64.0);
	const double requested_cap = luaL_optnumber(L, 6, 256.0);
	const double persistent_cap = luaL_optnumber(L, 7, requested_cap);
	if (!std::isfinite(requested_radius) || !std::isfinite(requested_cap) ||
			!std::isfinite(persistent_cap)) {
		lua_newtable(L);
		return 1;
	}
	const double radius_cap = std::max(0.0, std::min(requested_cap, persistent_cap));
	const double radius = std::max(0.0, std::min(requested_radius, radius_cap));
	luaL_checktype(L, 8, LUA_TFUNCTION);
	luaL_checktype(L, 9, LUA_TTABLE);
	luaL_checktype(L, 10, LUA_TTABLE);

	// Restore nearby persistent chunks before scanning the in-memory cache.
	lua_pushvalue(L, 8);
	lua_pushvalue(L, 1);
	lua_pushnumber(L, radius);
	lua_pushvalue(L, 5);
	lua_pushnumber(L, radius_cap);
	lua_call(L, 4, 0);

	std::vector<Candidate> candidates;
	std::vector<int> anchor_refs;
	std::unordered_set<std::string> seen;
	lua_pushnil(L);
	while (lua_next(L, 9) != 0) {
		if (lua_istable(L, -1)) {
			const int anchors = lua_gettop(L);
			for (int i = 1, count = lua_objlen(L, anchors); i <= count; ++i) {
				lua_rawgeti(L, anchors, i);
				const int anchor = lua_gettop(L);
				if (lua_istable(L, anchor)) {
					lua_getfield(L, anchor, "kind");
					const bool kind_matches =
							lua_isnumber(L, -1) && lua_tointeger(L, -1) == kind;
					lua_pop(L, 1);
					if (kind_matches) {
						lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
						lua_pushvalue(L, anchor);
						lua_call(L, 1, 1);
						if (lua_type(L, -1) == LUA_TSTRING) {
							size_t key_length = 0;
							const char *key_data = lua_tolstring(L, -1, &key_length);
							std::string key(key_data, key_length);
							if (seen.insert(key).second) {
								lua_pushvalue(L, 10);
								lua_pushvalue(L, -2);
								lua_rawget(L, -2);
								const bool unique =
										lua_isnumber(L, -1) && lua_tointeger(L, -1) == 1;
								lua_pop(L, 2);
								if (unique) {
									lua_getfield(L, anchor, "pos");
									const v3opos_t position = check_v3o(L, -1);
									lua_pop(L, 1);
									const double dx =
											static_cast<double>(position.X) - center.X;
									const double dy =
											static_cast<double>(position.Y) - center.Y;
									const double dz =
											static_cast<double>(position.Z) - center.Z;
									const double distance2 = dx * dx + dy * dy + dz * dz;
									if (distance2 <= radius * radius) {
										lua_pushvalue(L, anchor);
										anchor_refs.push_back(
												luaL_ref(L, LUA_REGISTRYINDEX));
										candidates.push_back(
												{static_cast<int>(anchor_refs.size() - 1),
														std::move(key), distance2});
									}
								}
							}
						}
						lua_pop(L, 1);
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1);
	}
	std::sort(candidates.begin(), candidates.end(),
			[](const Candidate &a, const Candidate &b) {
				return a.distance2 != b.distance2 ? a.distance2 < b.distance2
												  : a.key < b.key;
			});
	if (lua_isnumber(L, 4)) {
		const double requested_limit = lua_tonumber(L, 4);
		if (std::isfinite(requested_limit) && requested_limit >= 0.0 &&
				requested_limit < static_cast<double>(candidates.size()))
			candidates.resize(static_cast<size_t>(requested_limit));
	}
	lua_createtable(L, static_cast<int>(candidates.size()), 0);
	for (size_t i = 0; i < candidates.size(); ++i) {
		lua_rawgeti(L, LUA_REGISTRYINDEX, anchor_refs[candidates[i].index]);
		lua_createtable(L, 0, 3);
		lua_pushvalue(L, -2);
		lua_setfield(L, -2, "anchor");
		lua_pushnumber(L, candidates[i].distance2);
		lua_setfield(L, -2, "distance2");
		lua_pushlstring(L, candidates[i].key.data(), candidates[i].key.size());
		lua_setfield(L, -2, "key");
		lua_remove(L, -2);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	for (int ref : anchor_refs)
		luaL_unref(L, LUA_REGISTRYINDEX, ref);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_nearby_query_current(lua_State *L)
{
	luaL_checkstack(L, 16, "Earth anchor query factory stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_gettop(L) < 6)
		lua_settop(L, 6);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_call(L, 0, 1);
	lua_pushcfunction(L, l_native_earth_anchor_nearby_query);
	for (int i = 1; i <= 6; ++i)
		lua_pushvalue(L, i);
	lua_pushvalue(L, -8);
	for (int i = 2; i <= 4; ++i)
		lua_pushvalue(L, lua_upvalueindex(i));
	lua_call(L, 10, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_nearby_query_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TTABLE);
	lua_pushcclosure(L, l_native_earth_anchor_nearby_query_current, 4);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_query_helper(lua_State *L)
{
	const int mode = static_cast<int>(lua_tointeger(L, lua_upvalueindex(2)));
	if (mode != 2 && mode != 5 && lua_gettop(L) < 4)
		lua_settop(L, 4);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, 1);
	if (mode == 2) {
		lua_pushinteger(L, 5);
		lua_call(L, 2, 1);
		return 1;
	}
	if (mode == 5) {
		lua_pushvalue(L, 2);
		lua_pushvalue(L, lua_upvalueindex(3));
		lua_pushinteger(L, 128);
		lua_pushinteger(L, 32);
		lua_call(L, 5, 1);
		return 1;
	}
	const lua_Integer kind = mode == 1 ? 1 : mode == 3 ? 6 : 3;
	lua_pushinteger(L, kind);
	for (int index = 2; index <= 4; ++index)
		lua_pushvalue(L, index);
	lua_call(L, 5, 1);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_query_helpers_factory(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TFUNCTION);
	luaL_checknumber(L, 2);
	lua_newtable(L);
	const int helpers = lua_gettop(L);
	auto bind = [&](const char *name, lua_Integer mode) {
		lua_pushvalue(L, 1);
		lua_pushinteger(L, mode);
		lua_pushvalue(L, 2);
		lua_pushcclosure(L, l_native_earth_anchor_query_helper, 3);
		lua_setfield(L, helpers, name);
	};
	bind("nearby_street_anchors", 1);
	bind("nearby_pasture_anchors", 2);
	bind("nearby_food_venues", 3);
	bind("nearby_parks", 4);
	bind("nearby_shore_anchors", 5);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_find_selected(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TSTRING);
	for (int i = 1, count = lua_objlen(L, 1); i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		lua_getfield(L, -1, "key");
		const bool match = lua_type(L, -1) == LUA_TSTRING && lua_equal(L, -1, 2);
		lua_pop(L, 1);
		if (match)
			return 1;
		lua_pop(L, 1);
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_debug_route_status(lua_State *L)
{
	const v3opos_t player = check_v3o(L, 1);
	const v3opos_t anchor = check_v3o(L, 2);
	const bool valid = lua_toboolean(L, 3) != 0;
	if (!valid) {
		lua_pushliteral(L, "site_invalid");
		return 1;
	}
	const auto dx = std::abs(static_cast<double>(anchor.X) - player.X);
	const auto dy = std::abs(static_cast<double>(anchor.Y) - player.Y);
	const auto dz = std::abs(static_cast<double>(anchor.Z) - player.Z);
	if (dx > 24.0 || dy > 24.0 || dz > 24.0) {
		lua_pushliteral(L, "out_of_probe_range");
		return 1;
	}
	if (!lua_isfunction(L, 4)) {
		lua_pushliteral(L, "path_api_unavailable");
		return 1;
	}
	lua_pushvalue(L, 4);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushinteger(L, 1);
	lua_pushinteger(L, 2);
	lua_call(L, 4, 1);
	lua_pushstring(L, lua_toboolean(L, -1) ? "reachable" : "unreachable");
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_debug_species_status(lua_State *L)
{
	luaL_checkstack(L, 12, "Earth anchor debug species status stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	luaL_checktype(L, 4, LUA_TFUNCTION);
	std::string result;
	for (int i = 1, count = lua_objlen(L, 3); i <= count; ++i) {
		lua_rawgeti(L, 3, i);
		const int profile = lua_gettop(L);
		lua_rawgeti(L, profile, 1);
		size_t label_length = 0;
		const char *label = luaL_checklstring(L, -1, &label_length);
		std::string label_copy(label, label_length);
		lua_pop(L, 1);
		lua_pushvalue(L, 4);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, 2);
		for (int field = 2; field <= 6; ++field) {
			lua_rawgeti(L, profile, field);
		}
		lua_call(L, 7, 1);
		size_t status_length = 0;
		const char *status = luaL_checklstring(L, -1, &status_length);
		if (!result.empty())
			result.push_back(' ');
		result.append(label_copy);
		result.push_back('=');
		result.append(status, status_length);
		lua_pop(L, 2);
	}
	lua_pushlstring(L, result.data(), result.size());
	return 1;
}

int ModApiFmMob::l_native_earth_anchor_debug_spawn_status(lua_State *L)
{
	luaL_checkstack(L, 40, "Earth anchor debug spawn status stack");
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 5, LUA_TTABLE);
	lua_getfield(L, 2, "kind");
	const lua_Integer kind = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 2, "pos");
	const int anchor_pos = lua_gettop(L);
	lua_pushcfunction(L, l_native_earth_mob_anchor_source_key);
	lua_pushvalue(L, 2);
	lua_call(L, 1, 1);
	const int source_key = lua_gettop(L);
	const int base = lua_gettop(L);
	auto pushContext = [L](const char *name) { lua_getfield(L, 5, name); };
	auto pushStatus = [L](const std::string &status) {
		lua_pushlstring(L, status.data(), status.size());
	};
	std::string status = "this anchor kind does not spawn a mob";

	if (kind == 1) {
		bool citizens_enabled = true;
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "settings");
		const int settings = lua_gettop(L);
		lua_getfield(L, settings, "get_bool");
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, settings);
			lua_pushliteral(L, "fm_earth_mob_citizens");
			lua_pushboolean(L, 1);
			lua_call(L, 3, 1);
			citizens_enabled = lua_toboolean(L, -1) != 0;
		}
		lua_settop(L, base);
		if (!citizens_enabled) {
			status = "citizens_disabled";
		} else if (!lua_toboolean(L, 3)) {
			size_t length = 0;
			const char *reason = lua_tolstring(L, 4, &length);
			status = "site_invalid:";
			if (reason)
				status.append(reason, length);
		} else {
			pushContext("nearby_street_anchors");
			lua_pushvalue(L, 1);
			lua_call(L, 1, 1);
			const int anchors = lua_gettop(L);
			pushContext("citizen_population_target");
			lua_pushvalue(L, 1);
			lua_pushvalue(L, anchors);
			lua_call(L, 2, 1);
			const lua_Integer maximum = lua_tointeger(L, -1);
			lua_pop(L, 1);
			if (maximum == 0) {
				status = "pedestrian_cap_zero";
			} else {
				pushContext("active_pedestrian_count");
				lua_pushvalue(L, 1);
				lua_pushvalue(L, anchors);
				lua_call(L, 2, 1);
				const lua_Integer active = lua_tointeger(L, -1);
				lua_pop(L, 1);
				if (active >= maximum) {
					status = "pedestrian_population_limit";
				} else {
					size_t key_length = 0;
					const char *key = luaL_checklstring(L, source_key, &key_length);
					const std::string record_key =
							"citizen:" + std::string(key, key_length);
					pushContext("read_spawn_record");
					lua_pushlstring(L, record_key.data(), record_key.size());
					lua_call(L, 1, 1);
					if (lua_isnil(L, -1)) {
						status = "citizen_record_unavailable";
					} else if (!(lua_type(L, -1) == LUA_TSTRING &&
									   lua_objlen(L, -1) == 0)) {
						status = "citizen_anchor_already_registered";
					} else {
						lua_pop(L, 1);
						pushContext("schedule_state");
						lua_pushvalue(L, anchor_pos);
						lua_getfield(L, 2, "longitude");
						lua_call(L, 2, 2);
						const bool home = lua_type(L, -2) == LUA_TSTRING &&
										  std::string_view(lua_tostring(L, -2)) == "home";
						const lua_Number roam = lua_tonumber(L, -1);
						lua_pop(L, 2);
						if (home) {
							status = "eligible_subject_to_insert_checks";
						} else {
							lua_pushcfunction(L,
									l_native_earth_citizen_has_connected_street_destination);
							lua_pushvalue(L, anchor_pos);
							lua_pushvalue(L, source_key);
							lua_pushvalue(L, anchors);
							lua_pushnumber(L, roam);
							pushContext("check_site");
							lua_getglobal(L, "core");
							lua_getfield(L, -1, "native_mob_has_ground_path");
							lua_remove(L, -2);
							lua_call(L, 6, 1);
							status =
									lua_toboolean(L, -1)
											? "eligible_subject_to_insert_checks"
											: "no_connected_street_destination_in_bounded_sample";
							lua_pop(L, 1);
						}
					}
					lua_pop(L, 1);
				}
			}
		}
	} else if (kind == 5 || kind == 8 || kind == 9 || kind == 3) {
		const char *nearby_name = kind == 5	  ? "nearby_pasture_anchors"
								  : kind == 3 ? "nearby_parks"
											  : "nearby_shore_anchors";
		pushContext(nearby_name);
		lua_pushvalue(L, 1);
		if (kind == 8 || kind == 9)
			lua_pushinteger(L, kind);
		lua_call(L, kind == 8 || kind == 9 ? 2 : 1, 1);
		const int anchors = lua_gettop(L);
		lua_pushcfunction(L, l_native_earth_anchor_find_selected);
		lua_pushvalue(L, anchors);
		lua_pushvalue(L, source_key);
		lua_call(L, 2, 1);
		const int selected = lua_gettop(L);
		if (!lua_istable(L, selected)) {
			status = "anchor_outside_scheduler_sample";
		} else {
			const char *profiles_name = kind == 5	? "pasture_profiles"
										: kind == 8 ? "reed_profiles"
										: kind == 9 ? "sea_profiles"
													: "park_profiles";
			const char *status_name =
					kind == 5 ? "pasture_spawn_status" : "wildlife_anchor_spawn_status";
			lua_pushcfunction(L, l_native_earth_anchor_debug_species_status);
			lua_pushvalue(L, 1);
			lua_pushvalue(L, selected);
			pushContext(profiles_name);
			pushContext(status_name);
			lua_call(L, 4, 1);
			size_t length = 0;
			const char *text = luaL_checklstring(L, -1, &length);
			status.assign(text, length);
		}
		lua_settop(L, base);
	} else if (kind == 7) {
		status = "workplace_destination_only";
	}
	lua_settop(L, base);
	pushStatus(status);
	return 1;
}
