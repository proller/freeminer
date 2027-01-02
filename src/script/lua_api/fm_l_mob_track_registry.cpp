// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob_queries_common.h"

int ModApiFmMob::l_get_native_mobs_for_tracks(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		return 1;
	}
	const bool use_connected_players = lua_isnoneornil(L, 1);
	if (!use_connected_players)
		luaL_checktype(L, 1, LUA_TTABLE);
	auto *track_context = testFmMobTrackContext(L, 2);
	const bool effect_mode = track_context && lua_type(L, 4) == LUA_TSTRING &&
							 lua_type(L, 5) == LUA_TSTRING && env->getServer();
	std::string snow_texture;
	std::string den_texture;
	if (effect_mode) {
		snow_texture = lua_tostring(L, 4);
		den_texture = lua_tostring(L, 5);
	}
	const bool have_previous_samples = lua_istable(L, 2);
	lua_Integer now = 0;
	if (track_context && lua_isnumber(L, 3))
		now = lua_tointeger(L, 3);
	std::unordered_set<std::string> seen_samples;
	seen_samples.reserve(128);
	std::vector<v3opos_t> centers;
	if (use_connected_players) {
		const auto players = env->getPlayers();
		centers.reserve(players.size());
		for (RemotePlayer *player : players) {
			PlayerSAO *sao = player ? player->getPlayerSAO() : nullptr;
			if (!sao || sao->isGone())
				continue;
			const v3opos_t position = sao->getBasePosition();
			if (std::abs(position.X) <= fm_mob_limits::max_position_nodes &&
					std::abs(position.Y) <= fm_mob_limits::max_position_nodes &&
					std::abs(position.Z) <= fm_mob_limits::max_position_nodes)
				centers.push_back(position);
		}
	} else {
		const size_t center_count = lua_objlen(L, 1);
		if (center_count > 64)
			throw LuaError("get_native_mobs_for_tracks: too many player positions");
		centers.reserve(center_count);
		for (size_t i = 1; i <= center_count; ++i) {
			lua_rawgeti(L, 1, i);
			if (lua_type(L, -1) != LUA_TTABLE) {
				lua_pop(L, 1);
				throw LuaError("get_native_mobs_for_tracks: position must be a table");
			}
			double axis[3];
			const char *names[] = {"x", "y", "z"};
			for (int j = 0; j < 3; ++j) {
				lua_getfield(L, -1, names[j]);
				if (lua_type(L, -1) != LUA_TNUMBER) {
					lua_pop(L, 2);
					throw LuaError(
							"get_native_mobs_for_tracks: position needs numeric x, y, z");
				}
				axis[j] = lua_tonumber(L, -1);
				lua_pop(L, 1);
				if (!std::isfinite(axis[j]) ||
						std::abs(axis[j]) > fm_mob_limits::max_position_nodes) {
					lua_pop(L, 1);
					throw LuaError(
							"get_native_mobs_for_tracks: position is out of range");
				}
			}
			lua_pop(L, 1);
			centers.emplace_back(axis[0] * BS, axis[1] * BS, axis[2] * BS);
		}
	}
	if (centers.size() > 64)
		throw LuaError("get_native_mobs_for_tracks: too many player positions");

	static const std::unordered_set<std::string> track_species = {
			"freeminer:cow", "freeminer:sheep", "freeminer:rat", "freeminer:cave_rat"};
	auto &population = env->getMobEnvironment().getMobPopulationIndex();
	std::unordered_set<u16> visited;
	visited.reserve(128);
	if (!effect_mode)
		lua_newtable(L);
	const int result = effect_mode ? 0 : lua_gettop(L);
	size_t output = 0;
	size_t emitted = 0;
	constexpr size_t max_results = 512;
	for (const v3opos_t &center : centers) {
		population.visitActiveSpeciesNear(track_species, center, 33.0f * BS, [&](u16 id) {
			if ((effect_mode && emitted >= 128) ||
					(!effect_mode && output >= max_results))
				return true;
			auto *mob = dynamic_cast<FmMobSAO *>(env->getActiveObject(id));
			if (!mob || mob->isGone() || mob->getHP() <= 0)
				return false;
			const v3opos_t world_pos = mob->getBasePosition();
			if ((world_pos - center).getLengthSQ() >
					static_cast<double>(32 * BS) * (32 * BS))
				return false;
			if (!visited.insert(id).second)
				return false;
			const std::string &name = mob->getName();
			const std::string &guid = mob->getGUID();
			const v3f position = world_pos / BS;
			const bool hoofed = name == "freeminer:cow" || name == "freeminer:sheep";
			const bool rat = name == "freeminer:rat" || name == "freeminer:cave_rat";
			if (effect_mode && hoofed)
				++emitted;
			int entry = 0;
			if (!effect_mode) {
				lua_createtable(L, 0, 6);
				entry = lua_gettop(L);
				lua_pushlstring(L, name.data(), name.size());
				lua_setfield(L, entry, "name");
				lua_pushlstring(L, guid.data(), guid.size());
				lua_setfield(L, entry, "guid");
				push_v3f(L, position);
				lua_setfield(L, entry, "position");
			}
			if (name == "freeminer:cow" || name == "freeminer:sheep") {
				std::optional<v3f> previous;
				if (track_context) {
					auto sample = track_context->samples.find(guid);
					if (sample != track_context->samples.end())
						previous = sample->second.position;
					if (sample != track_context->samples.end() ||
							track_context->samples.size() < 512) {
						track_context->samples[guid] = {position, now};
						seen_samples.insert(guid);
					}
				} else if (have_previous_samples) {
					lua_getfield(L, 2, guid.c_str());
					if (lua_istable(L, -1)) {
						lua_getfield(L, -1, "pos");
						v3f saved_position;
						const char *axes[] = {"x", "y", "z"};
						bool valid = lua_istable(L, -1);
						float *components[] = {
								&saved_position.X, &saved_position.Y, &saved_position.Z};
						for (int axis = 0; axis < 3 && valid; ++axis) {
							lua_getfield(L, -1, axes[axis]);
							valid = lua_type(L, -1) == LUA_TNUMBER;
							if (valid) {
								const lua_Number value = lua_tonumber(L, -1);
								valid = std::isfinite(value) &&
										std::abs(value) <=
												fm_mob_limits::max_position_nodes;
								if (valid)
									*components[axis] = static_cast<float>(value);
							}
							lua_pop(L, 1);
						}
						if (valid)
							previous = saved_position;
						lua_pop(L, 1); // previous position
					}
					lua_pop(L, 1); // previous sample
				}
				if (previous) {
					const float dx = position.X - previous->X;
					const float dy = position.Y - previous->Y;
					const float dz = position.Z - previous->Z;
					const float length_sq = dx * dx + dz * dz;
					if (dx * dx + dy * dy + dz * dz >= 0.36f && length_sq > 0.0025f) {
						const v3f mid((position.X + previous->X) * 0.5f,
								std::min(position.Y, previous->Y),
								(position.Z + previous->Z) * 0.5f);
						const double gx = std::floor(mid.X + 0.5f);
						const double gy = std::floor(mid.Y - 0.1f);
						const double gz = std::floor(mid.Z + 0.5f);
						const pos_t limit = fm_mob_limits::max_position_nodes;
						if (std::abs(gx) <= limit && std::abs(gy) <= limit &&
								std::abs(gz) <= limit) {
							const v3pos_t ground(static_cast<pos_t>(gx),
									static_cast<pos_t>(gy), static_cast<pos_t>(gz));
							const MapNode node = env->getMap().getNodeTry(ground);
							if (node.getContent() != CONTENT_IGNORE &&
									node.getContent() != CONTENT_UNKNOWN) {
								const ContentFeatures &features =
										getGameDef(L)->ndef()->get(node);
								const bool snow =
										features.getGroup("snow") > 0 ||
										features.name == "default:snow" ||
										features.name == "default:snowblock" ||
										features.name == "default:dirt_with_snow";
								if (snow) {
									const float length = std::sqrt(length_sq);
									const float side_x = -dz / length * 0.12f;
									const float side_z = dx / length * 0.12f;
									if (effect_mode) {
										for (float side : {-1.0f, 1.0f})
											spawnMobTrackParticle(env,
													snow_texture +
															"^[colorize:#777777:100",
													v3f(mid.X + side_x * side,
															mid.Y + 0.02f,
															mid.Z + side_z * side),
													12.0f, 0.18f);
										spawnMobTrackParticle(env,
												snow_texture + "^[colorize:#777777:100",
												v3f(mid.X + dx / length * 0.28f,
														mid.Y + 0.02f,
														mid.Z + dz / length * 0.28f),
												12.0f, 0.11f);
										if (track_context->age_marks.size() >= 512)
											track_context->age_marks.pop_front();
										track_context->age_marks.push_back(
												{mid, side_x, side_z, now, 0});
									} else {
										lua_createtable(L, 0, 5);
										push_v3f(L, mid);
										lua_setfield(L, -2, "mid");
										lua_pushnumber(L, side_x);
										lua_setfield(L, -2, "side_x");
										lua_pushnumber(L, side_z);
										lua_setfield(L, -2, "side_z");
										lua_pushnumber(L, dx / length);
										lua_setfield(L, -2, "forward_x");
										lua_pushnumber(L, dz / length);
										lua_setfield(L, -2, "forward_z");
										lua_setfield(L, entry, "track_mark");
									}
								}
							}
						}
					}
				}
			}
			const std::string &goal = mob->getCurrentGoal();
			const v3pos_t home = mob->getHomePosition();
			const bool returning_to_den =
					rat && mob->isHomeDen() &&
					(goal == "return_home" || goal == "drop_carried_food");
			if (effect_mode && returning_to_den) {
				++emitted;
				auto sign = track_context->den_signs.find(guid);
				const bool has_sign = sign != track_context->den_signs.end();
				if ((!has_sign || now - sign->second >= 20) &&
						(has_sign || track_context->den_signs.size() < 256)) {
					const MapNode den_node = env->getMap().getNodeTry(home);
					if (den_node.getContent() != CONTENT_IGNORE &&
							den_node.getContent() != CONTENT_UNKNOWN) {
						const v3f center(home.X + 0.5f, home.Y + 0.05f, home.Z + 0.5f);
						for (float side : {-0.12f, 0.12f})
							spawnMobTrackParticle(env,
									den_texture + "^[colorize:#775533:140",
									v3f(center.X + side, center.Y, center.Z), 20.0f,
									0.12f);
						track_context->den_signs[guid] = now;
					}
				}
			}
			if (!effect_mode) {
				push_v3pos(L, home);
				lua_setfield(L, entry, "home");
				lua_pushboolean(L, mob->isHomeDen());
				lua_setfield(L, entry, "home_is_den");
				lua_pushlstring(L, goal.data(), goal.size());
				lua_setfield(L, entry, "goal");
				lua_rawseti(L, result, ++output);
			}
			return effect_mode ? emitted >= 128 : output >= max_results;
		});
		if ((!effect_mode && output >= max_results) || (effect_mode && emitted >= 128))
			break;
	}
	if (track_context) {
		for (auto it = track_context->samples.begin();
				it != track_context->samples.end();) {
			if (!seen_samples.contains(it->first) && now >= it->second.last_seen &&
					now - it->second.last_seen > 30)
				it = track_context->samples.erase(it);
			else
				++it;
		}
		for (auto it = track_context->den_signs.begin();
				it != track_context->den_signs.end();) {
			if (now >= it->second && now - it->second > 120)
				it = track_context->den_signs.erase(it);
			else
				++it;
		}
		if (effect_mode) {
			static const char *age_colors[] = {
					"#777777:160", "#5c5c5c:190", "#3f3f3f:220"};
			size_t age_particles = 0;
			for (auto it = track_context->age_marks.begin();
					it != track_context->age_marks.end();) {
				const lua_Integer age = now - it->time;
				if (age >= 12) {
					it = track_context->age_marks.erase(it);
					continue;
				}
				const unsigned int stage = static_cast<unsigned int>(
						std::min<lua_Integer>(3, std::max<lua_Integer>(0, age / 3)));
				if (stage > it->stage && age_particles + stage <= 96) {
					it->stage = stage;
					for (unsigned int dot = 1; dot <= stage; ++dot) {
						const float offset = (dot - (stage + 1) * 0.5f) * 0.11f;
						spawnMobTrackParticle(env,
								snow_texture + "^[colorize:" + age_colors[stage - 1],
								v3f(it->position.X + it->side_x * offset,
										it->position.Y + 0.035f,
										it->position.Z + it->side_z * offset),
								3.2f, 0.075f);
					}
					age_particles += stage;
				}
				++it;
			}
			lua_pushboolean(L, true);
			return 1;
		}
	}
	return 1;
}

// Return indexed active mobs matching one species and radius, with the ObjectRef
// and identity fields needed by recovery callers.
int ModApiFmMob::l_get_native_mob_identities_near(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_newtable(L);
		return 1;
	}
	luaL_checktype(L, 1, LUA_TTABLE);
	double center[3];
	const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 1, axes[i]);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			throw LuaError(
					"get_native_mob_identities_near: position must contain numeric x, y, z");
		}
		center[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(center[i]) ||
				std::abs(center[i]) > fm_mob_limits::max_position_nodes)
			throw LuaError("get_native_mob_identities_near: position is out of range");
	}
	const std::string species = readParam<std::string>(L, 2);
	if (species.empty() || species.size() > 128 || species.find(':') == std::string::npos)
		throw LuaError("get_native_mob_identities_near: invalid species name");
	const lua_Number radius = luaL_checknumber(L, 3);
	if (!std::isfinite(radius) || radius < 1.0 || radius > 128.0)
		throw LuaError("get_native_mob_identities_near: radius is out of range");
	const v3opos_t center_position(center[0] * BS, center[1] * BS, center[2] * BS);
	const double radius_world = radius * BS;
	const double radius_sq = radius_world * radius_world;
	auto &population = env->getMobEnvironment().getMobPopulationIndex();
	lua_newtable(L);
	const int result = lua_gettop(L);
	size_t output = 0;
	population.visitActiveSpeciesNear(
			species, center_position, static_cast<float>(radius_world), [&](u16 id) {
				auto *mob = dynamic_cast<FmMobSAO *>(env->getActiveObject(id));
				if (!mob || mob->isGone())
					return false;
				const v3opos_t position = mob->getBasePosition();
				if ((position - center_position).getLengthSQ() > radius_sq)
					return false;
				lua_createtable(L, 0, 5);
				const int entry = lua_gettop(L);
				push_objectRef(L, id);
				lua_setfield(L, entry, "object");
				const std::string &name = mob->getName();
				lua_pushlstring(L, name.data(), name.size());
				lua_setfield(L, entry, "name");
				const std::string &guid = mob->getGUID();
				lua_pushlstring(L, guid.data(), guid.size());
				lua_setfield(L, entry, "guid");
				lua_createtable(L, 0, 3);
				lua_pushnumber(L, position.X / BS);
				lua_setfield(L, -2, "x");
				lua_pushnumber(L, position.Y / BS);
				lua_setfield(L, -2, "y");
				lua_pushnumber(L, position.Z / BS);
				lua_setfield(L, -2, "z");
				lua_setfield(L, entry, "position");
				push_v3pos(L, mob->getHomePosition());
				lua_setfield(L, entry, "home");
				lua_rawseti(L, result, ++output);
				return false;
			});
	return 1;
}

// Selective scalar and identity fields for high-fan-out Lua queries. This
// avoids allocating the full diagnostics table and its genome/goal sub-tables.
int ModApiFmMob::l_native_mob_remembers_player(lua_State *L)
{
	ObjectRef *ref = checkObject<ObjectRef>(L, 1);
	auto *mob = dynamic_cast<FmMobSAO *>(ObjectRef::getobject(ref));
	size_t name_length = 0;
	const char *name = luaL_checklstring(L, 2, &name_length);
	const bool remembers = mob && !mob->isGone() && name_length > 0 &&
						   name_length <= 64 &&
						   mob->hasRecentPlayerAttacker(std::string(name, name_length));
	lua_pushboolean(L, remembers);
	return 1;
}

int ModApiFmMob::l_native_mob_trace_enabled(lua_State *L)
{
	const std::string species = readParam<std::string>(L, 1);
	const v3opos_t position = checkOposPos(L, 2);
	const std::string family_name = readParam<std::string>(L, 3);
	FmMobTraceFamily family;
	const bool selected =
			species.size() <= 256 && std::isfinite(position.X) &&
			std::isfinite(position.Y) && std::isfinite(position.Z) &&
			fm_mob_trace_family_by_name(family_name, family) &&
			FmMobTraceSelection::fromSettings().accepts(species, "", position, family);
	lua_pushboolean(L, selected);
	return 1;
}

int ModApiFmMob::l_is_native_mob_spawn_block_active(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3opos_t pos = checkOposPos(L, 1);
	if (!std::isfinite(pos.X) || !std::isfinite(pos.Y) || !std::isfinite(pos.Z) ||
			std::abs(pos.X) > fm_mob_limits::max_position_world ||
			std::abs(pos.Y) > fm_mob_limits::max_position_world ||
			std::abs(pos.Z) > fm_mob_limits::max_position_world) {
		lua_pushboolean(L, false);
		return 1;
	}
	const v3pos_t node_pos = oposToPos(pos, BS);
	lua_pushboolean(L, env->isActiveBlock(nodeBlockPosition(node_pos)));
	return 1;
}

int ModApiFmMob::l_get_native_mob_heat(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t pos = checkOposPos(L, 1);
	if (!std::isfinite(pos.X) || !std::isfinite(pos.Y) || !std::isfinite(pos.Z) ||
			std::abs(pos.X) > fm_mob_limits::max_position_world ||
			std::abs(pos.Y) > fm_mob_limits::max_position_world ||
			std::abs(pos.Z) > fm_mob_limits::max_position_world) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t node_pos = oposToPos(pos, BS);
	const auto block =
			env->getServerMap().getBlock(nodeBlockPosition(node_pos), false, true);
	if (!block) {
		lua_pushnil(L);
		return 1;
	}
	const auto heat = env->getServerMap().updateBlockHeat(
			env, node_pos, block.get(), nullptr, true);
	if (!block->heat_last_update.load())
		lua_pushnil(L);
	else
		lua_pushnumber(L, heat);
	return 1;
}

int ModApiFmMob::l_get_native_mob_humidity(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	if (!env) {
		lua_pushnil(L);
		return 1;
	}
	const v3opos_t pos = checkOposPos(L, 1);
	if (!std::isfinite(pos.X) || !std::isfinite(pos.Y) || !std::isfinite(pos.Z) ||
			std::abs(pos.X) > fm_mob_limits::max_position_world ||
			std::abs(pos.Y) > fm_mob_limits::max_position_world ||
			std::abs(pos.Z) > fm_mob_limits::max_position_world) {
		lua_pushnil(L);
		return 1;
	}
	const v3pos_t node_pos = oposToPos(pos, BS);
	const auto block =
			env->getServerMap().getBlock(nodeBlockPosition(node_pos), false, true);
	if (!block) {
		lua_pushnil(L);
		return 1;
	}
	const auto humidity = env->getServerMap().updateBlockHumidity(
			env, node_pos, block.get(), nullptr, true);
	if (!block->humidity_last_update.load())
		lua_pushnil(L);
	else
		lua_pushnumber(L, humidity);
	return 1;
}

int ModApiFmMob::l_get_native_mob_climate(lua_State *L)
{
	auto *env = dynamic_cast<ServerEnvironment *>(getEnv(L));
	auto pushUnavailable = [L]() {
		for (int i = 0; i < 5; ++i)
			lua_pushnil(L);
		return 5;
	};
	if (!env || !lua_istable(L, 1))
		return pushUnavailable();
	std::array<double, 3> position{};
	const char *axes[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, 1, axes[i]);
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			return pushUnavailable();
		}
		position[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(position[i]) ||
				std::abs(position[i]) > fm_mob_limits::max_position_nodes)
			return pushUnavailable();
	}
	std::optional<std::array<double, 6>> collision_box;
	if (!lua_isnil(L, 4)) {
		if (!lua_istable(L, 4))
			return pushUnavailable();
		std::array<double, 6> box{};
		for (int i = 0; i < 6; ++i) {
			lua_rawgeti(L, 4, i + 1);
			if (lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 1);
				return pushUnavailable();
			}
			box[i] = lua_tonumber(L, -1);
			lua_pop(L, 1);
			if (!std::isfinite(box[i]))
				return pushUnavailable();
		}
		if (box[0] > box[3] || box[1] > box[4] || box[2] > box[5])
			return pushUnavailable();
		collision_box = box;
	}
	fm_mob_climate::Limits limits;
	limits.has_climate_limits = !lua_isnoneornil(L, 6) || !lua_isnoneornil(L, 7) ||
								!lua_isnoneornil(L, 8) || !lua_isnoneornil(L, 9) ||
								!lua_isnoneornil(L, 10);
	limits.temperature_limits_numeric = lua_type(L, 6) == LUA_TNUMBER &&
										lua_type(L, 7) == LUA_TNUMBER &&
										lua_type(L, 10) == LUA_TNUMBER;
	limits.humidity_limits_numeric =
			lua_type(L, 8) == LUA_TNUMBER && lua_type(L, 9) == LUA_TNUMBER;
	limits.minimum_temperature =
			limits.temperature_limits_numeric ? lua_tonumber(L, 6) : 0.0;
	limits.maximum_temperature =
			limits.temperature_limits_numeric ? lua_tonumber(L, 7) : 0.0;
	limits.minimum_humidity = limits.humidity_limits_numeric ? lua_tonumber(L, 8) : 0.0;
	limits.maximum_humidity = limits.humidity_limits_numeric ? lua_tonumber(L, 9) : 0.0;
	limits.water_heat_offset =
			limits.temperature_limits_numeric ? lua_tonumber(L, 10) : 0.0;
	limits.configured_water_heat_offset = lua_isnumber(L, 10) ? lua_tonumber(L, 10) : 0.0;
	const fm_mob_climate::Result result = fm_mob_climate::sample(*env, position,
			lua_toboolean(L, 2), lua_toboolean(L, 3), collision_box, lua_toboolean(L, 5),
			limits, fm_mob_climate::testContext(L, 11));
	if (result.temperature)
		lua_pushnumber(L, *result.temperature);
	else
		lua_pushnil(L);
	if (result.humidity)
		lua_pushnumber(L, *result.humidity);
	else
		lua_pushnil(L);
	if (result.liquid_heat_adjustment)
		lua_pushnumber(L, *result.liquid_heat_adjustment);
	else
		lua_pushnil(L);
	if (result.temperature_allowed)
		lua_pushboolean(L, *result.temperature_allowed);
	else
		lua_pushnil(L);
	if (result.humidity_allowed)
		lua_pushboolean(L, *result.humidity_allowed);
	else
		lua_pushnil(L);
	return 5;
}
