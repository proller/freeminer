#include <limits>
#include <type_traits>
#include "common/c_converter.h"
#include "emerge.h"
#include "lua_api/l_internal.h"
#include "lua_api/l_mapgen.h"
#include "mapblock.h"
#include "mapgen/mapgen_earth.h"
#include "mapgen/mg_biome.h"
#include "mapgen/mg_decoration.h"
#include "mapgen/mg_ore.h"
#include "objdef.h"
#include "server.h"
#include "servermap.h"
#include "serverenvironment.h"

ObjDef *get_objdef(lua_State *L, int index, const ObjDefManager *objmgr);

int ModApiMapgen::l_get_gravity(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;
	const auto pos = read_v3pos(L, 1);
	GET_ENV_PTR_NO_MAP_LOCK;
	push_v3f(L, env->getFallingGravity(getNodeBlockPos(pos)) / BS);
	return 1;
}

// Update the vertical bounds of an existing mapgen definition without
// changing its handle or its position in the registration order.
int ModApiMapgen::l_set_mapgen_y_bounds(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;

	const std::string type = luaL_checkstring(L, 1);
	auto *emerge = getServer(L)->getEmergeManager();
	if (!emerge->m_mapgens.empty())
		return luaL_error(L, "mapgen bounds can only be changed during mod loading");
	ObjDefManager *manager;
	if (type == "biome")
		manager = emerge->getWritableBiomeManager();
	else if (type == "ore")
		manager = emerge->getWritableOreManager();
	else if (type == "decoration")
		manager = emerge->getWritableDecorationManager();
	else
		return luaL_error(L, "unknown mapgen definition type");

	ObjDef *object = get_objdef(L, 2, manager);
	if (!object)
		return luaL_error(L, "mapgen definition not found");

	const auto set_bounds = [&](auto &min_y, auto &max_y) {
		using bound_t = std::remove_reference_t<decltype(min_y)>;
		if (!lua_isnil(L, 3)) {
			lua_Integer value = luaL_checkinteger(L, 3);
			if (value < std::numeric_limits<bound_t>::min() ||
					value > std::numeric_limits<bound_t>::max())
				luaL_error(L, "mapgen y_min is out of range");
			min_y = value;
		}
		if (!lua_isnil(L, 4)) {
			lua_Integer value = luaL_checkinteger(L, 4);
			if (value < std::numeric_limits<bound_t>::min() ||
					value > std::numeric_limits<bound_t>::max())
				luaL_error(L, "mapgen y_max is out of range");
			max_y = value;
		}
	};

	if (type == "biome") {
		auto *biome = static_cast<Biome *>(object);
		set_bounds(biome->min_pos.Y, biome->max_pos.Y);
	} else if (type == "ore") {
		auto *ore = static_cast<Ore *>(object);
		set_bounds(ore->y_min, ore->y_max);
	} else {
		auto *decoration = static_cast<Decoration *>(object);
		set_bounds(decoration->y_min, decoration->y_max);
	}
	return 0;
}

// get_wind(pos)
// returns the wind at the position
int ModApiMapgen::l_get_wind(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;

	const auto pos = read_v3pos(L, 1);
	const auto block_add = lua_isnumber(L, 2) ? lua_tonumber(L, 2) : true;
	GET_ENV_PTR_NO_MAP_LOCK;
	push_v3f(L,
			env->getServerMap().updateBlockWind(env, pos, nullptr, nullptr, block_add));
	return 1;
}

// fm:
// get_ground_level(x = num, z = num)
int ModApiMapgen::l_get_ground_level(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;

	pos_t x = luaL_checkinteger(L, 1);
	pos_t z = luaL_checkinteger(L, 2);

	EmergeManager *emerge = getServer(L)->getEmergeManager();
	lua_pushinteger(L, emerge->getGroundLevelAtPoint(v2pos_t(x, z)));
	return 1;
}

int ModApiMapgen::l_earth_pos_to_ll(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;
	auto *mg = getMapgen(L);
	if (!mg) {
		auto *emerge = getServer(L)->getEmergeManager();
		if (!emerge->m_mapgens.empty())
			mg = emerge->m_mapgens.front();
	}
	auto *earth = dynamic_cast<MapgenEarth *>(mg);
	if (!earth)
		return luaL_error(L, "earth projection API requires the earth mapgen");
	const auto sample = earth->sampleEarth(check_v3pos(L, 1));
	lua_newtable(L);
	lua_pushnumber(L, sample.lat);
	lua_setfield(L, -2, "lat");
	lua_pushnumber(L, sample.lon);
	lua_setfield(L, -2, "lon");
	lua_pushnumber(L, sample.altitude);
	lua_setfield(L, -2, "altitude");
	return 1;
}

int ModApiMapgen::l_earth_ll_to_pos(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;
	auto *mg = getMapgen(L);
	if (!mg) {
		auto *emerge = getServer(L)->getEmergeManager();
		if (!emerge->m_mapgens.empty())
			mg = emerge->m_mapgens.front();
	}
	auto *earth = dynamic_cast<MapgenEarth *>(mg);
	if (!earth)
		return luaL_error(L, "earth projection API requires the earth mapgen");
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "lat");
	const double lat = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "lon");
	const double lon = luaL_checknumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "altitude");
	const bool automatic_altitude = lua_isnil(L, -1) && lua_toboolean(L, 2);
	double altitude = lua_isnil(L, -1) ? 0.0 : luaL_checknumber(L, -1);
	lua_pop(L, 1);
	if (automatic_altitude)
		altitude = std::max(earth->projectedElevation({lat, lon, 0}, 0),
						   double(earth->water_level)) +
				   2.0;
	const auto pos = earth->ll_to_pos3({lat, lon}, altitude);
	lua_newtable(L);
	lua_pushnumber(L, pos.X);
	lua_setfield(L, -2, "x");
	lua_pushnumber(L, pos.Y);
	lua_setfield(L, -2, "y");
	lua_pushnumber(L, pos.Z);
	lua_setfield(L, -2, "z");
	lua_pushboolean(L, earth->projection.curved);
	lua_setfield(L, -2, "curved");
	return 1;
}

int ModApiMapgen::l_request_earth_mob_anchor_rebuild(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;
	const v3pos_t position = read_v3pos(L, 1);
	const u32 id =
			getServer(L)->getEmergeManager()->requestEarthMobAnchorRebuild(position);
	if (id == 0) {
		lua_pushnil(L);
		return 1;
	}
	lua_pushinteger(L, id);
	return 1;
}

int ModApiMapgen::l_cancel_earth_mob_anchor_rebuild(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;
	const lua_Integer raw_id = luaL_checkinteger(L, 1);
	if (raw_id <= 0 || raw_id > std::numeric_limits<u32>::max())
		return luaL_argerror(L, 1, "rebuild request ID is out of range");
	const bool cancelled = getServer(L)->getEmergeManager()->cancelEarthMobAnchorRebuild(
			static_cast<u32>(raw_id));
	lua_pushboolean(L, cancelled);
	return 1;
}

int ModApiMapgen::l_poll_earth_mob_anchor_rebuild(lua_State *L)
{
	NO_MAP_LOCK_REQUIRED;
	const lua_Integer raw_id = luaL_checkinteger(L, 1);
	if (raw_id <= 0 || raw_id > std::numeric_limits<u32>::max())
		return luaL_argerror(L, 1, "rebuild request ID is out of range");
	FmEarthMobAnchorRebuildResult result;
	if (!getServer(L)->getEmergeManager()->pollEarthMobAnchorRebuild(
				static_cast<u32>(raw_id), &result)) {
		lua_pushnil(L);
		return 1;
	}
	lua_newtable(L);
	const auto push_position = [&](const char *field, const v3pos_t &position) {
		lua_newtable(L);
		lua_pushinteger(L, position.X);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, position.Y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, position.Z);
		lua_setfield(L, -2, "z");
		lua_setfield(L, -2, field);
	};
	push_position("minp", result.minp);
	push_position("maxp", result.maxp);
	if (!result.error.empty()) {
		lua_pushlstring(L, result.error.data(), result.error.size());
		lua_setfield(L, -2, "error");
	}
	lua_createtable(L, result.anchors.size(), 0);
	for (std::size_t i = 0; i < result.anchors.size(); ++i) {
		const auto &anchor = result.anchors[i];
		lua_newtable(L);
		lua_pushinteger(L, static_cast<int>(anchor.kind));
		lua_setfield(L, -2, "kind");
		const char source_type[1] = {anchor.source_type};
		lua_pushlstring(L, source_type, sizeof(source_type));
		lua_setfield(L, -2, "source_type");
		const std::string source_id = std::to_string(anchor.source_id);
		lua_pushlstring(L, source_id.data(), source_id.size());
		lua_setfield(L, -2, "source_id");
		lua_newtable(L);
		lua_pushinteger(L, anchor.position.X);
		lua_setfield(L, -2, "x");
		lua_pushinteger(L, anchor.position.Y);
		lua_setfield(L, -2, "y");
		lua_pushinteger(L, anchor.position.Z);
		lua_setfield(L, -2, "z");
		lua_setfield(L, -2, "pos");
		if (std::isfinite(anchor.latitude) && std::isfinite(anchor.longitude)) {
			lua_pushnumber(L, anchor.latitude);
			lua_setfield(L, -2, "latitude");
			lua_pushnumber(L, anchor.longitude);
			lua_setfield(L, -2, "longitude");
		}
		if (!anchor.opening_hours.empty()) {
			lua_pushlstring(L, anchor.opening_hours.data(), anchor.opening_hours.size());
			lua_setfield(L, -2, "opening_hours");
		}
		if (!anchor.route_id.empty()) {
			lua_pushlstring(L, anchor.route_id.data(), anchor.route_id.size());
			lua_setfield(L, -2, "route_id");
		}
		if (anchor.workplace_kind != fm_earth_mobs::WorkplaceKind::None) {
			lua_pushinteger(L, static_cast<int>(anchor.workplace_kind));
			lua_setfield(L, -2, "workplace_kind");
		}
		lua_rawseti(L, -2, i + 1);
	}
	lua_setfield(L, -2, "anchors");
	return 1;
}

// ===
