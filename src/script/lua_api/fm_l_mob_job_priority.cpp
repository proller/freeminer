// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "server/fm_village_core.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

int ModApiFmMob::l_native_mob_gather_recovery_eligible(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	auto text_is = [&](const char *key, std::string_view expected) {
		lua_getfield(L, 1, key);
		const char *value =
				lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
		const bool result = value && std::string_view(value) == expected;
		lua_pop(L, 1);
		return result;
	};
	auto truthy = [&](const char *key) {
		lua_getfield(L, 1, key);
		bool result = lua_toboolean(L, -1);
		lua_pop(L, 1);
		return result;
	};
	const bool eligible =
			text_is("kind", "gather") &&
			(truthy("planned") || text_is("managed_adapter", "quarry_descent") ||
					text_is("area_id", "idle_gather") ||
					text_is("area_id", "auto_forage")) &&
			!truthy("harvest_phase") && !truthy("resident");
	lua_pushboolean(L, eligible);
	return 1;
}

int ModApiFmMob::l_native_mob_job_index(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_isnoneornil(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 1);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "id");
			const bool matches = lua_equal(L, -1, 2);
			lua_pop(L, 2);
			if (matches) {
				lua_pushinteger(L, static_cast<lua_Integer>(i));
				return 1;
			}
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pushnil(L);
	return 1;
}

int ModApiFmMob::l_native_mob_project_job_indices(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_type(L, 2) != LUA_TSTRING && lua_type(L, 2) != LUA_TNUMBER) {
		lua_pushnil(L);
		return 1;
	}
	const bool stringify = lua_toboolean(L, 3) != 0;
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512) {
		lua_pushnil(L);
		return 1;
	}
	std::string requested;
	if (stringify) {
		size_t length = 0;
		const char *value = lua_tolstring(L, 2, &length);
		if (!value) {
			lua_pushnil(L);
			return 1;
		}
		requested.assign(value, length);
	}
	lua_createtable(L, static_cast<int>(count), 0);
	const int result = lua_gettop(L);
	std::size_t matches = 0;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "project");
			bool match = false;
			if (stringify) {
				if (lua_type(L, -1) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER) {
					size_t length = 0;
					const char *value = lua_tolstring(L, -1, &length);
					match = value && std::string_view(value, length) == requested;
				}
			} else {
				match = lua_equal(L, -1, 2);
			}
			lua_pop(L, 1);
			if (match) {
				lua_pushinteger(L, static_cast<lua_Integer>(i));
				lua_rawseti(L, result, static_cast<int>(++matches));
			}
		}
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_stuck_cut_mining_area(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int village = 1;
	const int work = 2;
	double coordinates[3];
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, work, i == 0 ? "x" : i == 1 ? "y" : "z");
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		coordinates[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(coordinates[i]) ||
				std::floor(coordinates[i]) != coordinates[i]) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	lua_getfield(L, village, "resource_areas");
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, false);
		return 1;
	}
	const int areas = 3;
	const std::size_t count = lua_objlen(L, areas);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, areas, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int area = 4;
		lua_getfield(L, area, "kind");
		const char *kind = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
		const bool mining_area = kind && std::string_view(kind) == "stone";
		lua_pop(L, 1);
		bool contains = mining_area;
		for (int axis = 0; contains && axis < 3; ++axis) {
			const char *name = axis == 0 ? "x" : axis == 1 ? "y" : "z";
			lua_getfield(L, area, "min");
			if (lua_istable(L, -1))
				lua_getfield(L, -1, name);
			else
				lua_pushnil(L);
			const bool has_min = lua_isnumber(L, -1);
			const double minimum = has_min ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 2);
			lua_getfield(L, area, "max");
			if (lua_istable(L, -1))
				lua_getfield(L, -1, name);
			else
				lua_pushnil(L);
			const bool has_max = lua_isnumber(L, -1);
			const double maximum = has_max ? lua_tonumber(L, -1) : 0.0;
			lua_pop(L, 2);
			contains = has_min && has_max && coordinates[axis] >= minimum &&
					   coordinates[axis] <= maximum;
		}
		lua_pop(L, 1);
		if (contains) {
			lua_pop(L, 1);
			lua_pushboolean(L, true);
			return 1;
		}
	}
	lua_pop(L, 1);
	lua_pushboolean(L, false);
	return 1;
}

int ModApiFmMob::l_native_mob_job_occupancy(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	struct Position
	{
		double x, y, z;
		bool operator==(const Position &other) const
		{
			return x == other.x && y == other.y && z == other.z;
		}
	};
	struct PositionHash
	{
		std::size_t operator()(const Position &position) const
		{
			const auto hx = std::hash<double>{}(position.x);
			const auto hy = std::hash<double>{}(position.y);
			const auto hz = std::hash<double>{}(position.z);
			return hx ^ (hy + 0x9e3779b9 + (hx << 6) + (hx >> 2)) ^
				   (hz + 0x9e3779b9 + (hy << 6) + (hy >> 2));
		}
	};
	auto readPosition = [&](int table, const char *field,
								std::optional<Position> &position) {
		lua_getfield(L, table, field);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return true;
		}
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int value = lua_gettop(L);
		double coordinates[3];
		for (int i = 0; i < 3; ++i) {
			lua_getfield(L, value, i == 0 ? "x" : i == 1 ? "y" : "z");
			if (lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 2);
				return false;
			}
			coordinates[i] = lua_tonumber(L, -1);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		if (!std::isfinite(coordinates[0]) || !std::isfinite(coordinates[1]) ||
				!std::isfinite(coordinates[2]))
			return false;
		position = Position{coordinates[0], coordinates[1], coordinates[2]};
		return true;
	};
	std::unordered_set<Position, PositionHash> targets, work_positions;
	lua_pushnil(L);
	while (lua_next(L, 2) != 0) {
		const bool ignored_lease = !lua_isnoneornil(L, 3) && lua_equal(L, -2, 3);
		if (!ignored_lease && lua_istable(L, -1)) {
			const int lease = lua_gettop(L);
			for (const auto &[field, positions] : {std::pair{"target", &targets},
						 std::pair{"work_pos", &work_positions}}) {
				std::optional<Position> position;
				if (!readPosition(lease, field, position)) {
					lua_pop(L, 2);
					lua_pushnil(L);
					return 1;
				}
				if (position)
					positions->insert(*position);
			}
		}
		lua_pop(L, 1);
	}
	lua_createtable(L, static_cast<int>(lua_objlen(L, 1)), 0);
	const int results = lua_gettop(L);
	const std::size_t count = lua_objlen(L, 1);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "id");
		const bool ignored_current_job = !lua_isnoneornil(L, 3) && lua_equal(L, -1, 3);
		bool has_active_lease = false;
		if (!lua_isnil(L, -1) &&
				(lua_type(L, -1) != LUA_TNUMBER || std::isfinite(lua_tonumber(L, -1)))) {
			lua_pushvalue(L, -1);
			lua_gettable(L, 2);
			has_active_lease = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		std::optional<Position> target, work_position;
		if (!readPosition(job, "target", target) ||
				!readPosition(job, "work_pos", work_position)) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const bool occupied = (has_active_lease && !ignored_current_job) ||
							  (target && targets.count(*target)) ||
							  (work_position && work_positions.count(*work_position));
		lua_pop(L, 1);
		lua_pushboolean(L, occupied);
		lua_rawseti(L, results, static_cast<int>(i));
	}
	return 1;
}

int ModApiFmMob::l_native_mob_job_dependency_state(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const double monotonic_now = luaL_checknumber(L, 2);
	std::optional<double> world_now;
	if (lua_type(L, 3) == LUA_TNUMBER) {
		const double value = lua_tonumber(L, 3);
		if (std::isfinite(value) && value >= 0)
			world_now = value;
	}
	const std::size_t count = lua_objlen(L, 1);
	lua_createtable(L, static_cast<int>(count), 0);
	const int results = lua_gettop(L);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		bool retry_ready = true;
		lua_getfield(L, job, "dependency_retry_at");
		if (lua_type(L, -1) == LUA_TNUMBER) {
			const double retry_at = lua_tonumber(L, -1);
			lua_getfield(L, job, "dependency_retry_clock");
			const bool uses_world_clock =
					lua_type(L, -1) == LUA_TSTRING &&
					std::string_view(lua_tostring(L, -1)) == "world";
			lua_pop(L, 1);
			if (uses_world_clock) {
				retry_ready = world_now && retry_at == retry_at && *world_now >= retry_at;
			} else if (world_now && retry_at == retry_at && retry_at > *world_now + 300) {
				// Legacy monotonic deadlines from before a reboot must not block
				// prerequisite recovery for an unbounded period.
				retry_ready = true;
			} else {
				retry_ready = retry_at == retry_at && monotonic_now >= retry_at;
			}
		}
		lua_pop(L, 1);
		lua_getfield(L, job, "depends_on");
		bool dependencies_ready = lua_isnil(L, -1);
		if (lua_istable(L, -1)) {
			dependencies_ready = true;
			lua_pushnil(L);
			if (lua_next(L, -2) != 0) {
				dependencies_ready = false;
				lua_pop(L, 2);
			}
		}
		lua_pop(L, 1);
		lua_createtable(L, 0, 2);
		lua_pushboolean(L, retry_ready);
		lua_setfield(L, -2, "retry_ready");
		lua_pushboolean(L, dependencies_ready);
		lua_setfield(L, -2, "dependencies_ready");
		lua_rawseti(L, results, static_cast<int>(i));
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_job_dependencies_satisfied(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "depends_on");
	bool satisfied = lua_isnil(L, -1);
	if (lua_istable(L, -1)) {
		satisfied = true;
		lua_pushnil(L);
		if (lua_next(L, -2) != 0) {
			satisfied = false;
			lua_pop(L, 2);
		}
	}
	lua_pop(L, 1);
	lua_pushboolean(L, satisfied);
	return 1;
}

int ModApiFmMob::l_native_mob_job_dependency_retry_ready(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const double monotonic_now = luaL_checknumber(L, 2);
	std::optional<double> world_now;
	lua_getglobal(L, "core");
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, "get_gametime");
		if (lua_isfunction(L, -1)) {
			if (lua_pcall(L, 0, 1, 0) == 0) {
				if (lua_type(L, -1) == LUA_TNUMBER) {
					const double value = lua_tonumber(L, -1);
					if (std::isfinite(value) && value >= 0.0)
						world_now = value;
				}
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
			}
		} else {
			lua_pop(L, 1);
		}
	}
	lua_pop(L, 1);
	lua_getfield(L, 1, "dependency_retry_at");
	if (lua_type(L, -1) != LUA_TNUMBER) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
		return 1;
	}
	const double retry_at = lua_tonumber(L, -1);
	lua_pop(L, 1);
	lua_getfield(L, 1, "dependency_retry_clock");
	const bool uses_world_clock = lua_type(L, -1) == LUA_TSTRING &&
								  std::string_view(lua_tostring(L, -1)) == "world";
	lua_pop(L, 1);
	bool ready = false;
	if (uses_world_clock) {
		ready = world_now && *world_now >= retry_at;
	} else if (world_now && retry_at == retry_at && retry_at > *world_now + 300.0) {
		// A legacy monotonic deadline from before a reboot must not block recovery.
		ready = true;
	} else {
		ready = std::isfinite(monotonic_now) && monotonic_now >= retry_at;
	}
	lua_pushboolean(L, ready);
	return 1;
}

int ModApiFmMob::l_native_mob_resolve_completed_prerequisite(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TNUMBER);
	const lua_Number completed_id = lua_tonumber(L, 2);
	if (!std::isfinite(completed_id) || std::floor(completed_id) != completed_id)
		return luaL_error(L, "completed job ID must be a finite integer");
	const std::size_t count = lua_objlen(L, 1);
	lua_createtable(L, static_cast<int>(count), 0);
	const int changes = lua_gettop(L);
	int change_index = 0;
	for (std::size_t job_index = 1; job_index <= count; ++job_index) {
		lua_rawgeti(L, 1, static_cast<int>(job_index));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "depends_on");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int dependencies = lua_gettop(L);
		const std::size_t dependency_count = lua_objlen(L, dependencies);
		std::size_t remove_index = 0;
		for (std::size_t i = dependency_count; i > 0; --i) {
			lua_rawgeti(L, dependencies, static_cast<int>(i));
			const bool match =
					lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == completed_id;
			lua_pop(L, 1);
			if (match) {
				remove_index = i;
				break;
			}
		}
		if (remove_index != 0) {
			lua_createtable(L, 0, 2);
			const int change = lua_gettop(L);
			lua_pushvalue(L, job);
			lua_setfield(L, change, "job");
			lua_pushvalue(L, dependencies);
			lua_setfield(L, change, "previous");
			lua_rawseti(L, changes, ++change_index);

			lua_createtable(L, static_cast<int>(dependency_count - 1), 0);
			const int replacement = lua_gettop(L);
			int output_index = 0;
			for (std::size_t i = 1; i <= dependency_count; ++i) {
				if (i == remove_index)
					continue;
				lua_rawgeti(L, dependencies, static_cast<int>(i));
				lua_rawseti(L, replacement, ++output_index);
			}
			lua_setfield(L, job, "depends_on");
			lua_pop(L, 1); // old dependency table
		} else {
			lua_pop(L, 1); // dependency table
		}
		lua_pop(L, 1); // job
	}
	return 1;
}

int ModApiFmMob::l_native_mob_defer_failed_prerequisite(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	const int jobs = 1;
	const int job = 2;
	lua_getfield(L, job, "id");
	if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)) ||
			std::floor(lua_tonumber(L, -1)) != lua_tonumber(L, -1))
		return luaL_error(L, "prerequisite job ID must be a finite integer");
	const lua_Number job_id = lua_tonumber(L, -1);
	lua_pop(L, 1);

	bool is_prerequisite = false;
	const std::size_t job_count = lua_objlen(L, jobs);
	for (std::size_t i = 1; i <= job_count && !is_prerequisite; ++i) {
		lua_rawgeti(L, jobs, static_cast<int>(i));
		if (lua_istable(L, -1)) {
			lua_getfield(L, -1, "depends_on");
			if (lua_istable(L, -1)) {
				const std::size_t dependency_count = lua_objlen(L, -1);
				for (std::size_t j = 1; j <= dependency_count; ++j) {
					lua_rawgeti(L, -1, static_cast<int>(j));
					is_prerequisite = lua_type(L, -1) == LUA_TNUMBER &&
									  lua_tonumber(L, -1) == job_id;
					lua_pop(L, 1);
					if (is_prerequisite)
						break;
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	if (!is_prerequisite) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_getfield(L, job, "dependency_failure_count");
	const lua_Number old_failures =
			lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0.0;
	lua_pop(L, 1);
	const lua_Number failures = std::min(3.0, old_failures + 1.0);
	if (failures >= 3.0) {
		lua_pushboolean(L, false);
		lua_pushliteral(L, "retire");
		return 2;
	}

	lua_Number delay = lua_type(L, 3) == LUA_TNUMBER ? lua_tonumber(L, 3) : 120.0;
	if (!std::isfinite(delay))
		delay = 120.0;
	delay = std::max(15.0, std::min(300.0, delay));
	const auto valid_time = [L](int index) -> std::optional<lua_Number> {
		if (lua_type(L, index) != LUA_TNUMBER)
			return std::nullopt;
		const lua_Number value = lua_tonumber(L, index);
		return std::isfinite(value) && value >= 0.0 ? std::optional<lua_Number>(value)
													: std::nullopt;
	};
	const auto world_now = valid_time(4);
	const auto monotonic_now = valid_time(5);
	const auto now = world_now ? world_now : monotonic_now;
	if (!now || !std::isfinite(*now + delay)) {
		lua_pushboolean(L, false);
		return 1;
	}

	lua_pushnumber(L, 0);
	lua_setfield(L, job, "failure_count");
	lua_pushnumber(L, failures);
	lua_setfield(L, job, "dependency_failure_count");
	lua_pushnumber(L, *now + delay);
	lua_setfield(L, job, "dependency_retry_at");
	if (world_now)
		lua_pushliteral(L, "world");
	else
		lua_pushnil(L);
	lua_setfield(L, job, "dependency_retry_clock");
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_repair_job_dependencies(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512) {
		lua_pushnil(L);
		return 1;
	}
	const auto read_id = [](lua_State *state, int index, std::int64_t *value) {
		if (lua_type(state, index) != LUA_TNUMBER)
			return false;
		const double number = lua_tonumber(state, index);
		constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;
		if (!std::isfinite(number) || std::floor(number) != number || number < 1 ||
				number > MAX_SAFE_INTEGER)
			return false;
		*value = static_cast<std::int64_t>(number);
		return true;
	};
	const auto read_string_field = [](lua_State *state, int table, const char *field) {
		lua_getfield(state, table, field);
		std::string value;
		if (lua_type(state, -1) == LUA_TSTRING) {
			std::size_t length = 0;
			const char *text = lua_tolstring(state, -1, &length);
			if (length <= 256)
				value.assign(text, length);
		}
		lua_pop(state, 1);
		return value;
	};
	std::vector<fm_village_core::JobDependencyNode> jobs;
	jobs.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		fm_village_core::JobDependencyNode node;
		lua_getfield(L, job, "id");
		const bool valid_id = read_id(L, -1, &node.id);
		lua_pop(L, 1);
		if (!valid_id) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		node.kind = read_string_field(L, job, "kind");
		node.item = read_string_field(L, job, "item");
		node.output = read_string_field(L, job, "output");
		lua_getfield(L, job, "depends_on");
		if (!lua_isnil(L, -1)) {
			if (!lua_istable(L, -1)) {
				node.malformed_prerequisites = true;
			} else {
				const int dependency_table = lua_gettop(L);
				std::vector<std::pair<std::size_t, std::int64_t>> ordered;
				lua_pushnil(L);
				while (lua_next(L, dependency_table) != 0) {
					const double key =
							lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : 0.0;
					std::int64_t dependency = 0;
					if (!std::isfinite(key) || std::floor(key) != key || key < 1 ||
							key > 512 || !read_id(L, -1, &dependency)) {
						node.malformed_prerequisites = true;
					} else {
						ordered.emplace_back(static_cast<std::size_t>(key), dependency);
					}
					lua_pop(L, 1);
				}
				std::sort(ordered.begin(), ordered.end(),
						[](const auto &a, const auto &b) { return a.first < b.first; });
				for (std::size_t index = 0; index < ordered.size(); ++index) {
					if (ordered[index].first != index + 1)
						node.malformed_prerequisites = true;
					node.prerequisites.push_back(ordered[index].second);
				}
			}
		}
		lua_pop(L, 2);
		jobs.push_back(std::move(node));
	}
	const auto repaired = fm_village_core::repair_job_dependencies(jobs);
	if (!repaired) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, static_cast<int>(count), 0);
	for (std::size_t i = 0; i < count; ++i) {
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, static_cast<lua_Number>(jobs[i].id));
		lua_setfield(L, -2, "id");
		lua_pushboolean(L, repaired->changed_jobs[i]);
		lua_setfield(L, -2, "changed");
		const auto &dependencies = repaired->prerequisites[i];
		lua_createtable(L, static_cast<int>(dependencies.size()), 0);
		for (std::size_t j = 0; j < dependencies.size(); ++j) {
			lua_pushnumber(L, static_cast<lua_Number>(dependencies[j]));
			lua_rawseti(L, -2, static_cast<int>(j + 1));
		}
		lua_setfield(L, -2, "depends_on");
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_pushboolean(L, repaired->changed);
	return 2;
}

int ModApiFmMob::l_native_mob_job_dependency_link_allowed(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const auto read_id = [](lua_State *state, int index, std::int64_t *value) {
		if (lua_type(state, index) != LUA_TNUMBER)
			return false;
		const double number = lua_tonumber(state, index);
		constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;
		if (!std::isfinite(number) || std::floor(number) != number || number < 1 ||
				number > MAX_SAFE_INTEGER)
			return false;
		*value = static_cast<std::int64_t>(number);
		return true;
	};
	std::int64_t parent = 0;
	std::int64_t child = 0;
	if (!read_id(L, 2, &parent) || !read_id(L, 3, &child)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512) {
		lua_pushboolean(L, false);
		return 1;
	}
	std::vector<fm_village_core::JobDependencyNode> jobs;
	jobs.reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		const int job = lua_gettop(L);
		fm_village_core::JobDependencyNode node;
		lua_getfield(L, job, "id");
		const bool valid_id = read_id(L, -1, &node.id);
		lua_pop(L, 1);
		if (!valid_id) {
			lua_pop(L, 1);
			lua_pushboolean(L, false);
			return 1;
		}
		lua_getfield(L, job, "depends_on");
		if (!lua_isnil(L, -1)) {
			if (!lua_istable(L, -1)) {
				node.malformed_prerequisites = true;
			} else {
				const int dependency_table = lua_gettop(L);
				std::vector<std::pair<std::size_t, std::int64_t>> ordered;
				lua_pushnil(L);
				while (lua_next(L, dependency_table) != 0) {
					const double key =
							lua_type(L, -2) == LUA_TNUMBER ? lua_tonumber(L, -2) : 0.0;
					std::int64_t dependency = 0;
					if (!std::isfinite(key) || std::floor(key) != key || key < 1 ||
							key > 512 || !read_id(L, -1, &dependency)) {
						node.malformed_prerequisites = true;
					} else {
						ordered.emplace_back(static_cast<std::size_t>(key), dependency);
					}
					lua_pop(L, 1);
				}
				std::sort(ordered.begin(), ordered.end(),
						[](const auto &a, const auto &b) { return a.first < b.first; });
				for (std::size_t index = 0; index < ordered.size(); ++index) {
					if (ordered[index].first != index + 1)
						node.malformed_prerequisites = true;
					node.prerequisites.push_back(ordered[index].second);
				}
			}
		}
		lua_pop(L, 2);
		jobs.push_back(std::move(node));
	}
	lua_pushboolean(L, fm_village_core::can_link_job_dependency(jobs, parent, child));
	return 1;
}

int ModApiFmMob::l_native_mob_preempt_job_candidates(lua_State *L)
{
	auto fail = [L](const char *message) {
		lua_pushnil(L);
		lua_pushstring(L, message);
		return 2;
	};
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	if (!lua_isnoneornil(L, 3) && !lua_isfunction(L, 3))
		return fail("eligibility callback must be a function or nil");
	luaL_checktype(L, 4, LUA_TFUNCTION);
	luaL_checktype(L, 5, LUA_TNUMBER);
	luaL_checktype(L, 6, LUA_TSTRING);
	luaL_checktype(L, 7, LUA_TTABLE);
	luaL_checktype(L, 8, LUA_TTABLE);
	luaL_checktype(L, 9, LUA_TNUMBER);
	luaL_checktype(L, 10, LUA_TTABLE);
	luaL_checktype(L, 11, LUA_TBOOLEAN);
	const std::size_t count = lua_objlen(L, 1);
	if (count > 512)
		return fail("preemption batch exceeds 512 jobs");
	auto state_array = [&](const char *field) {
		lua_getfield(L, 2, field);
		if (!lua_istable(L, -1) || lua_objlen(L, -1) != count) {
			lua_pop(L, 1);
			return 0;
		}
		return lua_gettop(L);
	};
	const int occupied = state_array("occupied");
	const int dependencies = state_array("dependencies");
	const int cargo = state_array("cargo");
	const int tool = state_array("tool");
	if (!occupied || !dependencies || !cargo || !tool)
		return fail("invalid native preemption state arrays");
	const double minimum_priority = lua_tonumber(L, 9);
	if (!std::isfinite(minimum_priority))
		return fail("invalid preemption priority threshold");
	const bool wielded_hoe = lua_toboolean(L, 11) != 0;
	lua_createtable(L, static_cast<int>(count), 0);
	const int candidates = lua_gettop(L);
	std::size_t candidate_count = 0;
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return fail("invalid preemption job");
		const int job = lua_gettop(L);
		bool occupied_job, cargo_ready, tool_ready;
		lua_rawgeti(L, occupied, static_cast<int>(i));
		const bool occupied_valid = lua_isboolean(L, -1);
		occupied_job = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_rawgeti(L, cargo, static_cast<int>(i));
		const bool cargo_valid = lua_isboolean(L, -1);
		cargo_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_rawgeti(L, tool, static_cast<int>(i));
		const bool tool_valid = lua_isboolean(L, -1);
		tool_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!occupied_valid || !cargo_valid || !tool_valid)
			return fail("malformed native preemption state value");
		lua_rawgeti(L, dependencies, static_cast<int>(i));
		if (!lua_istable(L, -1))
			return fail("malformed native preemption dependency state");
		const int dependency = lua_gettop(L);
		lua_getfield(L, dependency, "retry_ready");
		const bool retry_valid = lua_isboolean(L, -1);
		const bool retry_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		lua_getfield(L, dependency, "dependencies_ready");
		const bool dependencies_valid = lua_isboolean(L, -1);
		const bool dependencies_ready = lua_toboolean(L, -1) != 0;
		lua_pop(L, 2);
		if (!retry_valid || !dependencies_valid)
			return fail("malformed native preemption dependency readiness");
		lua_getfield(L, job, "kind");
		const bool inventory_delivery =
				lua_type(L, -1) == LUA_TSTRING &&
				std::string_view(lua_tostring(L, -1)) == "deliver";
		lua_pop(L, 1);
		if (inventory_delivery) {
			lua_getfield(L, job, "inventory_delivery");
			const bool enabled = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (enabled) {
				lua_pushvalue(L, 4);
				lua_pushvalue(L, job);
				lua_pushvalue(L, 7);
				lua_pushvalue(L, 6);
				lua_pushvalue(L, 10);
				if (lua_pcall(L, 4, 1, 0) != 0) {
					lua_pop(L, 1);
					return fail("inventory-delivery preemption callback failed");
				}
				cargo_ready = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
			}
		}
		lua_getfield(L, job, "id");
		const bool current_job = lua_equal(L, -1, 5);
		lua_pop(L, 1);
		bool resident_matches = true;
		lua_getfield(L, job, "resident");
		resident_matches = !lua_toboolean(L, -1) || lua_equal(L, -1, 6);
		lua_pop(L, 1);
		bool available = retry_ready && dependencies_ready && !current_job &&
						 !occupied_job && cargo_ready && (tool_ready || wielded_hoe) &&
						 resident_matches;
		if (available && lua_isfunction(L, 3)) {
			lua_pushvalue(L, 3);
			lua_pushvalue(L, job);
			if (lua_pcall(L, 1, 1, 0) != 0) {
				lua_pop(L, 2);
				return fail("preemption eligibility callback failed");
			}
			available = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
		}
		double priority = 0;
		if (available) {
			lua_pushvalue(L, 8);
			lua_getfield(L, job, "id");
			lua_gettable(L, -2);
			const bool has_inherited = lua_toboolean(L, -1) != 0;
			if (has_inherited && lua_type(L, -1) != LUA_TNUMBER) {
				lua_pop(L, 2);
				return fail("invalid inherited preemption priority");
			}
			if (has_inherited) {
				priority = lua_tonumber(L, -1);
				lua_pop(L, 1);
			} else {
				lua_pop(L, 1);
				lua_getfield(L, job, "priority");
				if (lua_type(L, -1) != LUA_TNUMBER) {
					lua_pop(L, 2);
					return fail("invalid job preemption priority");
				}
				priority = lua_tonumber(L, -1);
				lua_pop(L, 1);
			}
			available = std::isfinite(priority) && priority >= minimum_priority;
		}
		if (available) {
			lua_getfield(L, job, "target");
			const bool has_target = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (has_target) {
				lua_createtable(L, 0, 3);
				const int candidate = lua_gettop(L);
				lua_pushvalue(L, job);
				lua_setfield(L, candidate, "job");
				lua_pushnumber(L, priority);
				lua_setfield(L, candidate, "priority");
				lua_getfield(L, job, "role");
				lua_getfield(L, 7, "role");
				const bool preferred = lua_equal(L, -1, -2);
				lua_pop(L, 2);
				lua_pushboolean(L, preferred);
				lua_setfield(L, candidate, "preferred");
				lua_rawseti(L, candidates, static_cast<int>(++candidate_count));
			}
		}
		lua_pop(L, 1);
	}
	return 1;
}

int ModApiFmMob::l_native_mob_preempt_candidates(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	auto readCoordinate = [&](int table, const char *axis,
								  std::optional<double> &coordinate) {
		lua_getfield(L, table, axis);
		if (lua_type(L, -1) == LUA_TNUMBER) {
			const double value = lua_tonumber(L, -1);
			if (std::isfinite(value))
				coordinate = value;
		}
		lua_pop(L, 1);
		return coordinate.has_value();
	};
	std::optional<double> origin_x, origin_y, origin_z;
	if (!readCoordinate(2, "x", origin_x) || !readCoordinate(2, "y", origin_y) ||
			!readCoordinate(2, "z", origin_z)) {
		lua_pushnil(L);
		return 1;
	}
	struct Candidate
	{
		double priority;
		double distance;
		double id;
		bool preferred;
		int index;
	};
	std::vector<Candidate> candidates;
	candidates.reserve(4);
	auto less = [](const Candidate &left, const Candidate &right) {
		if (left.priority != right.priority)
			return left.priority > right.priority;
		if (left.distance != right.distance)
			return left.distance < right.distance;
		if (left.preferred != right.preferred)
			return left.preferred;
		return left.id < right.id;
	};
	const std::size_t count = lua_objlen(L, 1);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 1, static_cast<int>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const int candidate = lua_gettop(L);
		lua_getfield(L, candidate, "priority");
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const double priority = lua_tonumber(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, candidate, "preferred");
		const bool preferred = lua_toboolean(L, -1);
		lua_pop(L, 1);
		lua_getfield(L, candidate, "job");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "target");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 3);
			lua_pushnil(L);
			return 1;
		}
		const int target = lua_gettop(L);
		std::optional<double> target_x, target_y, target_z;
		if (!readCoordinate(target, "x", target_x) ||
				!readCoordinate(target, "y", target_y) ||
				!readCoordinate(target, "z", target_z)) {
			lua_pop(L, 3);
			lua_pushnil(L);
			return 1;
		}
		const double dx = *target_x - *origin_x;
		const double dy = *target_y - *origin_y;
		const double dz = *target_z - *origin_z;
		const double distance = dx * dx + dy * dy + dz * dz;
		lua_getfield(L, job, "id");
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 4);
			lua_pushnil(L);
			return 1;
		}
		const double id = lua_tonumber(L, -1);
		lua_pop(L, 4);
		if (!std::isfinite(priority) || !std::isfinite(id)) {
			lua_pushnil(L);
			return 1;
		}
		if (!std::isfinite(distance) || distance > 32.0 * 32.0)
			continue;
		Candidate current{priority, distance, id, preferred, static_cast<int>(i)};
		if (candidates.size() < 4) {
			candidates.push_back(current);
			std::push_heap(candidates.begin(), candidates.end(), less);
		} else if (less(current, candidates.front())) {
			std::pop_heap(candidates.begin(), candidates.end(), less);
			candidates.back() = current;
			std::push_heap(candidates.begin(), candidates.end(), less);
		}
	}
	std::sort_heap(candidates.begin(), candidates.end(), less);
	const std::size_t selected = candidates.size();
	lua_createtable(L, static_cast<int>(selected), 0);
	for (std::size_t i = 0; i < selected; ++i) {
		lua_pushinteger(L, candidates[i].index);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	return 1;
}

int ModApiFmMob::l_native_mob_inherited_job_priorities(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	struct Job
	{
		double id;
		double priority;
		int source_index;
		std::vector<std::size_t> children;
		std::size_t parents = 0;
	};
	std::vector<Job> jobs;
	std::unordered_map<double, std::size_t> by_id;
	lua_getfield(L, 1, "jobs");
	if (lua_isnil(L, -1)) {
		lua_newtable(L);
		return 1;
	}
	if (!lua_istable(L, -1)) {
		lua_pushnil(L);
		return 1;
	}
	const int job_list = lua_gettop(L);
	const std::size_t count = lua_objlen(L, job_list);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, job_list, i);
		if (!lua_istable(L, -1)) {
			lua_pushnil(L);
			return 1;
		}
		const int job = lua_gettop(L);
		lua_getfield(L, job, "id");
		if (lua_type(L, -1) != LUA_TNUMBER) {
			lua_pop(L, 2);
			continue;
		}
		const double id = lua_tonumber(L, -1);
		lua_pop(L, 1);
		if (!std::isfinite(id)) {
			lua_pushnil(L);
			return 1;
		}
		if (by_id.count(id)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, job, "priority");
		double priority = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0;
		lua_pop(L, 1);
		if (!std::isfinite(priority)) {
			lua_pushnil(L);
			return 1;
		}
		lua_getfield(L, job, "kind");
		const bool build = lua_type(L, -1) == LUA_TSTRING &&
						   std::string_view(lua_tostring(L, -1)) == "build";
		lua_pop(L, 1);
		if (build) {
			lua_getfield(L, 1, "projects");
			if (lua_istable(L, -1)) {
				const int projects = lua_gettop(L);
				lua_getfield(L, job, "project");
				if (!lua_isstring(L, -1) && !lua_isnil(L, -1)) {
					lua_pushnil(L);
					return 1;
				}
				lua_pushvalue(L, -1);
				lua_gettable(L, projects);
				if (!lua_toboolean(L, -1)) {
					lua_pop(L, 1);
					if (lua_isnil(L, -1)) {
						lua_pop(L, 1);
						lua_pushliteral(L, "nil");
					} else {
						lua_tolstring(L, -1, nullptr);
					}
					lua_pushvalue(L, -1);
					lua_gettable(L, projects);
				}
				if (lua_istable(L, -1)) {
					lua_getfield(L, -1, "template");
					if (lua_type(L, -1) == LUA_TSTRING) {
						const std::string_view name(lua_tostring(L, -1));
						if (name.rfind("starter_house", 0) == 0 ||
								name.rfind("starter_room", 0) == 0)
							priority = std::max(priority, 95.0);
					}
					lua_pop(L, 1);
				} else if (!lua_isnil(L, -1) && lua_toboolean(L, -1)) {
					lua_pushnil(L);
					return 1;
				}
				lua_pop(L, 2);
			} else if (!lua_isnil(L, -1) && lua_toboolean(L, -1)) {
				lua_pushnil(L);
				return 1;
			}
			lua_pop(L, 1);
		}
		by_id.emplace(id, jobs.size());
		jobs.push_back({id, priority, static_cast<int>(i), {}, 0});
		lua_pop(L, 1);
	}
	for (std::size_t parent = 0; parent < jobs.size(); ++parent) {
		lua_rawgeti(L, job_list, jobs[parent].source_index);
		lua_getfield(L, -1, "depends_on");
		if (lua_istable(L, -1)) {
			const std::size_t dependencies = lua_objlen(L, -1);
			for (std::size_t i = 1; i <= dependencies; ++i) {
				lua_rawgeti(L, -1, i);
				if (lua_isnil(L, -1)) {
					lua_pop(L, 1);
					break;
				}
				if (lua_type(L, -1) == LUA_TNUMBER) {
					const auto found = by_id.find(lua_tonumber(L, -1));
					if (found != by_id.end()) {
						jobs[parent].children.push_back(found->second);
						++jobs[found->second].parents;
					}
				}
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 2);
	}
	std::vector<std::size_t> ready;
	for (std::size_t i = 0; i < jobs.size(); ++i)
		if (jobs[i].parents == 0)
			ready.push_back(i);
	for (std::size_t i = 0; i < ready.size(); ++i) {
		Job &parent = jobs[ready[i]];
		parent.priority = std::min(100.0, parent.priority);
		for (std::size_t child_index : parent.children) {
			Job &child = jobs[child_index];
			child.priority = std::max(child.priority, parent.priority + 1);
			if (--child.parents == 0)
				ready.push_back(child_index);
		}
	}
	if (ready.size() != jobs.size()) {
		lua_pushnil(L);
		return 1;
	}
	lua_createtable(L, 0, jobs.size());
	for (const Job &job : jobs) {
		lua_pushnumber(L, job.id);
		lua_pushnumber(L, job.priority);
		lua_settable(L, -3);
	}
	return 1;
}
