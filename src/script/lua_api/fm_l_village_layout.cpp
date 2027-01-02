// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_planning.h"

#include "common/c_converter.h"
#include "server/fm_village_layout.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace
{

int invalid(lua_State *L, const char *message)
{
	lua_pushnil(L);
	lua_pushstring(L, message);
	return 2;
}

bool read_position(lua_State *L, int table, v3pos_t *value)
{
	if (!lua_istable(L, table))
		return false;
	const int absolute = table < 0 ? lua_gettop(L) + table + 1 : table;
	const std::array<const char *, 3> fields{{"x", "y", "z"}};
	const double minimum = static_cast<double>(std::numeric_limits<pos_t>::min());
	const double maximum = static_cast<double>(std::numeric_limits<pos_t>::max());
	for (std::size_t i = 0; i < fields.size(); ++i) {
		lua_getfield(L, absolute, fields[i]);
		const bool is_number = lua_type(L, -1) == LUA_TNUMBER;
		const double number = is_number ? lua_tonumber(L, -1) : 0.0;
		const bool valid = is_number && std::isfinite(number) &&
						   std::floor(number) == number && number >= minimum &&
						   number <= maximum;
		lua_pop(L, 1);
		if (!valid)
			return false;
		(*value)[i] = static_cast<pos_t>(number);
	}
	return true;
}

bool read_positions(
		lua_State *L, int table, std::size_t maximum, std::vector<v3pos_t> *positions)
{
	if (!lua_istable(L, table))
		return false;
	const std::size_t count = lua_objlen(L, table);
	if (count == 0 || count > maximum)
		return false;
	positions->reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		v3pos_t pos;
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		const bool valid = read_position(L, -1, &pos);
		lua_pop(L, 1);
		if (!valid)
			return false;
		positions->push_back(pos);
	}
	return true;
}

bool dense_array_count(lua_State *L, int table, std::size_t maximum, std::size_t *count)
{
	if (!lua_istable(L, table))
		return false;
	const int absolute = table < 0 ? lua_gettop(L) + table + 1 : table;
	std::size_t entries = 0;
	std::size_t greatest_index = 0;
	lua_pushnil(L);
	while (lua_next(L, absolute) != 0) {
		if (lua_type(L, -2) == LUA_TNUMBER) {
			const double number = lua_tonumber(L, -2);
			if (!std::isfinite(number) || std::floor(number) != number || number < 1.0 ||
					number > static_cast<double>(maximum)) {
				lua_pop(L, 2);
				return false;
			}
			const auto index = static_cast<std::size_t>(number);
			++entries;
			if (index > greatest_index)
				greatest_index = index;
		}
		lua_pop(L, 1);
	}
	if (entries == 0 || entries != greatest_index)
		return false;
	*count = entries;
	return true;
}

bool read_rotations(lua_State *L, int table, std::vector<int> *rotations)
{
	if (!lua_istable(L, table))
		return false;
	const std::size_t count = lua_objlen(L, table);
	if (count == 0 || count > fm_village_layout::MAX_ROTATIONS)
		return false;
	rotations->clear();
	rotations->reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		const bool is_number = lua_type(L, -1) == LUA_TNUMBER;
		const double number = is_number ? lua_tonumber(L, -1) : 0.0;
		const bool valid = is_number && std::isfinite(number) &&
						   std::floor(number) == number && number >= 0.0 &&
						   number <= 270.0;
		lua_pop(L, 1);
		if (!valid)
			return false;
		rotations->push_back(static_cast<int>(number));
	}
	return true;
}

bool read_variants(
		lua_State *L, int table, std::vector<fm_village_layout::LayoutVariant> *variants)
{
	std::size_t count = 0;
	if (!dense_array_count(L, table, fm_village_layout::MAX_VARIANTS, &count))
		return false;
	variants->reserve(count);
	for (std::size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, table, static_cast<lua_Integer>(i));
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int variant_index = lua_gettop(L);
		fm_village_layout::LayoutVariant variant;

		lua_getfield(L, variant_index, "id");
		const bool id_is_string = lua_type(L, -1) == LUA_TSTRING;
		if (id_is_string) {
			std::size_t size = 0;
			const char *data = lua_tolstring(L, -1, &size);
			variant.id.assign(data, size);
		}
		lua_pop(L, 1);
		if (!id_is_string) {
			lua_pop(L, 1);
			return false;
		}

		lua_getfield(L, variant_index, "positions");
		std::size_t position_count = 0;
		const bool positions_valid =
				dense_array_count(
						L, -1, fm_village_layout::MAX_POSITIONS, &position_count) &&
				read_positions(
						L, -1, fm_village_layout::MAX_POSITIONS, &variant.positions);
		lua_pop(L, 1);
		if (!positions_valid) {
			lua_pop(L, 1);
			return false;
		}

		lua_getfield(L, variant_index, "entrance");
		const bool entrance_valid = read_position(L, -1, &variant.entrance);
		lua_pop(L, 1);
		if (!entrance_valid) {
			lua_pop(L, 1);
			return false;
		}
		variants->push_back(std::move(variant));
		lua_pop(L, 1);
	}
	return true;
}

void push_bounds(lua_State *L, const fm_village_layout::LayoutBounds &bounds)
{
	lua_createtable(L, 0, 6);
	lua_pushinteger(L, bounds.min_x);
	lua_setfield(L, -2, "min_x");
	lua_pushinteger(L, bounds.min_y);
	lua_setfield(L, -2, "min_y");
	lua_pushinteger(L, bounds.min_z);
	lua_setfield(L, -2, "min_z");
	lua_pushinteger(L, bounds.max_x);
	lua_setfield(L, -2, "max_x");
	lua_pushinteger(L, bounds.max_y);
	lua_setfield(L, -2, "max_y");
	lua_pushinteger(L, bounds.max_z);
	lua_setfield(L, -2, "max_z");
}

void push_candidate(lua_State *L, const fm_village_layout::LayoutCandidate &candidate)
{
	lua_createtable(L, 0, 6);
	push_v3pos(L, candidate.origin);
	lua_setfield(L, -2, "origin");
	lua_pushinteger(L, candidate.origin_index);
	lua_setfield(L, -2, "origin_index");
	lua_pushinteger(L, candidate.rotation);
	lua_setfield(L, -2, "rotation");
	push_bounds(L, candidate.bounds);
	lua_setfield(L, -2, "bounds");
	lua_createtable(L, static_cast<int>(candidate.floor.size()), 0);
	for (std::size_t i = 0; i < candidate.floor.size(); ++i) {
		push_v3pos(L, candidate.floor[i]);
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
	lua_setfield(L, -2, "floor");
	push_v3pos(L, candidate.entrance);
	lua_setfield(L, -2, "entrance");
}

void push_candidates(lua_State *L,
		const std::vector<fm_village_layout::LayoutCandidate> &candidates,
		bool variant_ids)
{
	lua_createtable(L, static_cast<int>(candidates.size()), 0);
	for (std::size_t i = 0; i < candidates.size(); ++i) {
		const auto &candidate = candidates[i];
		push_candidate(L, candidate);
		if (variant_ids) {
			lua_pushlstring(L, candidate.variant_id.data(), candidate.variant_id.size());
			lua_setfield(L, -2, "variant_id");
		}
		lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
	}
}

} // namespace

int ModApiFmVillagePlanning::l_native_village_compile_layout(lua_State *L)
{
	fm_village_layout::LayoutInput input;
	if (!read_positions(L, 1, fm_village_layout::MAX_ORIGINS, &input.origins))
		return invalid(L, "origins must contain 1 to 24 integral finite positions");
	if (!read_positions(L, 2, fm_village_layout::MAX_POSITIONS, &input.positions))
		return invalid(L, "positions must contain 1 to 64 integral finite positions");
	if (!read_position(L, 3, &input.entrance))
		return invalid(L, "entrance must be an integral finite position");
	if (!lua_isnoneornil(L, 4) && !read_rotations(L, 4, &input.rotations))
		return invalid(L, "rotations must contain 1 to 4 quarter turns");

	const auto candidates = fm_village_layout::compile_layout(input);
	if (!candidates)
		return invalid(L, "invalid layout bounds or duplicate/invalid rotations");
	push_candidates(L, *candidates, false);
	return 1;
}

int ModApiFmVillagePlanning::l_native_village_compile_layout_variants(lua_State *L)
{
	fm_village_layout::LayoutVariantsInput input;
	if (!read_positions(L, 1, fm_village_layout::MAX_ORIGINS, &input.origins))
		return invalid(L, "origins must contain 1 to 24 integral finite positions");
	if (!read_variants(L, 2, &input.variants))
		return invalid(
				L, "variants must be dense templates with ids, positions, and entrances");
	if (!lua_isnoneornil(L, 3) && !read_rotations(L, 3, &input.rotations))
		return invalid(L, "rotations must contain 1 to 4 quarter turns");

	const auto candidates = fm_village_layout::compile_layout_variants(input);
	if (!candidates)
		return invalid(
				L, "invalid variant ids, layout bounds, candidate count, or rotations");
	push_candidates(L, *candidates, true);
	return 1;
}
