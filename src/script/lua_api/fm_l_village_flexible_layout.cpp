// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <cmath>
#include <string>

namespace
{
using namespace FmVillageLua;

struct LayoutOffset
{
	double x, y, z;
};

const LayoutOffset kEntranceOffset{-1.0, 1.0, 1.0};

void pushRotatedOffset(lua_State *L, const LayoutOffset &position, double rotation)
{
	double x = position.x;
	double y = position.y;
	double z = position.z;
	if (rotation == 90) {
		x = -position.z;
		z = position.x;
	} else if (rotation == 180) {
		x = -position.x;
		z = -position.z;
	} else if (rotation == 270) {
		x = position.z;
		z = -position.x;
	}
	pushPosition(L, x, y, z);
}

bool sameBounds(lua_State *L, int first, int second)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	if (!lua_toboolean(L, first) || !lua_toboolean(L, second))
		return false;
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	for (const char *axis : {"min_x", "min_y", "min_z", "max_x", "max_y", "max_z"}) {
		lua_getfield(L, first, axis);
		const int a = absoluteIndex(L, -1);
		lua_getfield(L, second, axis);
		const int b = absoluteIndex(L, -1);
		const bool equal = luaValuesEqual(L, a, b);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

bool samePosition(lua_State *L, int first, int second)
{
	first = absoluteIndex(L, first);
	second = absoluteIndex(L, second);
	if (!lua_toboolean(L, first) || !lua_toboolean(L, second))
		return false;
	if (!lua_istable(L, first) || !lua_istable(L, second))
		return false;
	for (const char *axis : {"x", "y", "z"}) {
		lua_getfield(L, first, axis);
		const int a = absoluteIndex(L, -1);
		lua_getfield(L, second, axis);
		const int b = absoluteIndex(L, -1);
		const bool equal = luaValuesEqual(L, a, b);
		lua_pop(L, 2);
		if (!equal)
			return false;
	}
	return true;
}

bool getApiTable(lua_State *L, int api, const char *name)
{
	api = absoluteIndex(L, api);
	lua_getfield(L, api, name);
	return lua_istable(L, -1) != 0;
}

void pushLegacyCandidate(
		lua_State *L, int api, int template_id, int origin, double rotation)
{
	lua_createtable(L, 0, 7);
	const int candidate = absoluteIndex(L, -1);
	lua_pushvalue(L, template_id);
	lua_setfield(L, candidate, "variant_id");
	if (!callApi(L, api, "_copy", {origin}, 1))
		lua_pushnil(L);
	lua_setfield(L, candidate, "origin");
	setNumberField(L, candidate, "origin_index", 1);
	setNumberField(L, candidate, "rotation", rotation);
	lua_pushnumber(L, rotation);
	const int rotation_index = absoluteIndex(L, -1);
	if (!callApi(L, api, "get_template_bounds", {template_id, rotation_index}, 1))
		lua_pushnil(L);
	lua_remove(L, rotation_index);
	lua_setfield(L, candidate, "bounds");
	pushRotatedOffset(L, kEntranceOffset, rotation);
	lua_setfield(L, candidate, "entrance");
	lua_createtable(L, 0, 0);
	lua_setfield(L, candidate, "floor");
}

int pushLegacyCandidateList(
		lua_State *L, int api, int template_id, int origin, double rotation)
{
	pushLegacyCandidate(L, api, template_id, origin, rotation);
	const int candidate = absoluteIndex(L, -1);
	lua_getfield(L, candidate, "bounds");
	const bool has_bounds = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_createtable(L, 0, has_bounds ? 1 : 0);
	const int list = absoluteIndex(L, -1);
	if (has_bounds) {
		lua_pushvalue(L, candidate);
		lua_rawseti(L, list, 1);
	}
	return 1;
}

int pushAlternatives(lua_State *L, int api, int template_id)
{
	if (getApiTable(L, api, "_house_variant_families")) {
		const int families = absoluteIndex(L, -1);
		lua_pushvalue(L, template_id);
		lua_gettable(L, families);
		if (lua_toboolean(L, -1)) {
			if (!callApi(L, api, "_copy", {-1}, 1))
				lua_pushnil(L);
			lua_remove(L, -2);
			return 1;
		}
		lua_pop(L, 1);
		lua_pushnil(L);
		while (lua_next(L, families) != 0) {
			const int registered = absoluteIndex(L, -1);
			bool found = false;
			if (lua_istable(L, registered)) {
				for (std::size_t index = 1, count = lua_objlen(L, registered);
						index <= count; ++index) {
					lua_rawgeti(L, registered, static_cast<lua_Integer>(index));
					found = luaValuesEqual(L, -1, template_id);
					lua_pop(L, 1);
					if (found)
						break;
				}
			}
			if (found) {
				if (!callApi(L, api, "_copy", {registered}, 1))
					lua_pushnil(L);
				return 1;
			}
			lua_pop(L, 1); // value; keep key
		}
	}
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, template_id);
	lua_rawseti(L, -2, 1);
	return 1;
}

bool sameFamily(lua_State *L, int api, int first, int second)
{
	if (luaValuesEqual(L, first, second))
		return true;
	pushAlternatives(L, api, first);
	const int alternatives = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, alternatives); index <= count;
			++index) {
		lua_rawgeti(L, alternatives, static_cast<lua_Integer>(index));
		const bool matches = luaValuesEqual(L, -1, second);
		lua_pop(L, 1);
		if (matches)
			return true;
	}
	return false;
}

bool adaptiveTemplate(lua_State *L, int api, int template_id)
{
	if (getApiTable(L, api, "_house_variant_families")) {
		const int families = absoluteIndex(L, -1);
		lua_pushvalue(L, template_id);
		lua_gettable(L, families);
		const bool direct = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (direct)
			return true;
		lua_pushnil(L);
		while (lua_next(L, families) != 0) {
			const int family = absoluteIndex(L, -1);
			bool found = false;
			if (lua_istable(L, family)) {
				for (std::size_t index = 1, count = lua_objlen(L, family); index <= count;
						++index) {
					lua_rawgeti(L, family, static_cast<lua_Integer>(index));
					found = luaValuesEqual(L, -1, template_id);
					lua_pop(L, 1);
					if (found)
						break;
				}
			}
			lua_pop(L, 1); // value; keep key
			if (found)
				return true;
		}
	}
	if (getApiTable(L, api, "_house_plank_templates")) {
		const int templates = absoluteIndex(L, -1);
		lua_pushnil(L);
		while (lua_next(L, templates) != 0) {
			const bool matches = luaValuesEqual(L, -1, template_id);
			lua_pop(L, 1); // value; keep key
			if (matches)
				return true;
		}
	}
	return false;
}

bool validateCandidates(
		lua_State *L, int api, int candidates, int variants, int rotations, int origin)
{
	if (!lua_istable(L, candidates) || !lua_istable(L, variants) ||
			!lua_istable(L, rotations))
		return false;
	const std::size_t candidate_count = lua_objlen(L, candidates);
	const std::size_t variant_count = lua_objlen(L, variants);
	const std::size_t rotation_count = lua_objlen(L, rotations);
	if (rotation_count == 0 || candidate_count != variant_count * rotation_count)
		return false;
	for (std::size_t index = 1; index <= candidate_count; ++index) {
		lua_rawgeti(L, candidates, static_cast<lua_Integer>(index));
		const int candidate = absoluteIndex(L, -1);
		if (!lua_istable(L, candidate)) {
			lua_pop(L, 1);
			return false;
		}
		const std::size_t variant_index = (index - 1) / rotation_count + 1;
		const std::size_t rotation_index = index - (variant_index - 1) * rotation_count;
		lua_rawgeti(L, variants, static_cast<lua_Integer>(variant_index));
		const int template_id = absoluteIndex(L, -1);
		lua_rawgeti(L, rotations, static_cast<lua_Integer>(rotation_index));
		const int rotation = absoluteIndex(L, -1);
		bool ok = true;
		lua_getfield(L, candidate, "variant_id");
		ok = luaValuesEqual(L, -1, template_id);
		lua_pop(L, 1);
		if (ok) {
			lua_getfield(L, candidate, "rotation");
			ok = luaValuesEqual(L, -1, rotation);
			lua_pop(L, 1);
		}
		if (ok) {
			double origin_index = 0;
			ok = numberField(L, candidate, "origin_index", &origin_index) &&
				 origin_index == 1.0;
		}
		if (ok) {
			lua_getfield(L, candidate, "origin");
			ok = samePosition(L, -1, origin);
			lua_pop(L, 1);
		}
		if (ok) {
			if (!callApi(L, api, "get_template_bounds", {template_id, rotation}, 1))
				lua_pushnil(L);
			const int bounds = absoluteIndex(L, -1);
			lua_getfield(L, candidate, "bounds");
			ok = sameBounds(L, -1, bounds);
			lua_pop(L, 2);
		}
		if (ok) {
			double rotation_value = lua_tonumber(L, rotation);
			pushRotatedOffset(L, kEntranceOffset, rotation_value);
			lua_getfield(L, candidate, "entrance");
			ok = samePosition(L, -1, -2);
			lua_pop(L, 2);
		}
		if (ok) {
			lua_getfield(L, candidate, "floor");
			ok = lua_istable(L, -1) != 0;
			lua_pop(L, 1);
		}
		lua_pop(L, 3); // rotation, template_id, candidate
		if (!ok)
			return false;
	}
	return true;
}

int houseLayoutAlternatives(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	return pushAlternatives(L, api, 1);
}

int houseLayoutSameFamily(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	lua_pushboolean(L, sameFamily(L, api, 1, 2) ? 1 : 0);
	return 1;
}

int adaptiveHouseTemplate(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	lua_pushboolean(L, adaptiveTemplate(L, api, 1) ? 1 : 0);
	return 1;
}

int houseEntrancePosition(lua_State *L)
{
	double rotation = 0;
	if (!lua_isnoneornil(L, 2)) {
		if (!lua_isnumber(L, 2)) {
			lua_pushnil(L);
			return 1;
		}
		rotation = lua_tonumber(L, 2);
	}
	double ox = 0, oy = 0, oz = 0;
	if (!readPosition(L, 1, &ox, &oy, &oz)) {
		lua_pushnil(L);
		return 1;
	}
	pushRotatedOffset(L, kEntranceOffset, rotation);
	const int offset = absoluteIndex(L, -1);
	double dx = 0, dy = 0, dz = 0;
	readPosition(L, offset, &dx, &dy, &dz);
	lua_pop(L, 1);
	pushPosition(L, ox + dx, oy + dy, oz + dz);
	return 1;
}

bool pushTemplatePositions(lua_State *L, int api, int template_id, int *out_positions)
{
	if (!callApi(L, api, "get_build_template_definition", {template_id}, 1))
		lua_pushnil(L);
	const int definition = absoluteIndex(L, -1);
	if (lua_istable(L, definition))
		lua_getfield(L, definition, "steps");
	else
		lua_pushnil(L);
	const int steps = absoluteIndex(L, -1);
	lua_createtable(L, 0, 0);
	const int positions = absoluteIndex(L, -1);
	if (lua_istable(L, steps)) {
		for (std::size_t index = 1, count = lua_objlen(L, steps); index <= count;
				++index) {
			lua_rawgeti(L, steps, static_cast<lua_Integer>(index));
			const int step = absoluteIndex(L, -1);
			if (lua_istable(L, step)) {
				lua_getfield(L, step, "pos");
				lua_rawseti(L, positions, static_cast<lua_Integer>(index));
			} else {
				lua_pushnil(L);
				lua_rawseti(L, positions, static_cast<lua_Integer>(index));
			}
			lua_pop(L, 1); // step
		}
	}
	*out_positions = positions;
	return true;
}

void pushOriginArray(lua_State *L, int origin)
{
	lua_createtable(L, 1, 0);
	lua_pushvalue(L, origin);
	lua_rawseti(L, -2, 1);
}

void pushRotationsArray(lua_State *L, std::initializer_list<double> rotations)
{
	lua_createtable(L, static_cast<int>(rotations.size()), 0);
	int index = 1;
	for (double rotation : rotations) {
		lua_pushnumber(L, rotation);
		lua_rawseti(L, -2, index++);
	}
}

void pushEntranceArray(lua_State *L)
{
	lua_createtable(L, 0, 3);
	setNumberField(L, -1, "x", kEntranceOffset.x);
	setNumberField(L, -1, "y", kEntranceOffset.y);
	setNumberField(L, -1, "z", kEntranceOffset.z);
}

int houseLayoutCandidates(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int template_id = 1;
	const int origin = 2;
	if (!callApi(L, api, "_position", {origin}, 1))
		lua_pushnil(L);
	const bool origin_valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!origin_valid) {
		lua_createtable(L, 0, 0);
		return 1;
	}
	bool has_fixed = !lua_isnoneornil(L, 3);
	double fixed_rotation = 0;
	if (has_fixed) {
		if (!lua_isnumber(L, 3)) {
			lua_createtable(L, 0, 0);
			return 1;
		}
		fixed_rotation = lua_tonumber(L, 3);
		if (fixed_rotation != 0 && fixed_rotation != 90 && fixed_rotation != 180 &&
				fixed_rotation != 270) {
			lua_createtable(L, 0, 0);
			return 1;
		}
	}
	if (!adaptiveTemplate(L, api, template_id))
		return pushLegacyCandidateList(L, api, template_id, origin, fixed_rotation);
	if (!hasCoreFunction(L, "native_village_compile_layout"))
		return pushLegacyCandidateList(L, api, template_id, origin, fixed_rotation);

	int positions = 0;
	pushTemplatePositions(L, api, template_id, &positions);
	const std::size_t position_count = lua_objlen(L, positions);
	if (position_count == 0 || position_count > 64)
		return pushLegacyCandidateList(L, api, template_id, origin, fixed_rotation);

	if (has_fixed)
		pushRotationsArray(L, {fixed_rotation});
	else
		pushRotationsArray(L, {0, 90, 180, 270});
	const int rotations = absoluteIndex(L, -1);
	const std::size_t rotation_count = lua_objlen(L, rotations);
	pushOriginArray(L, origin);
	const int origin_array = absoluteIndex(L, -1);
	pushEntranceArray(L);
	const int entrance = absoluteIndex(L, -1);

	pushCoreFunction(L, "native_village_compile_layout");
	lua_pushvalue(L, origin_array);
	lua_pushvalue(L, positions);
	lua_pushvalue(L, entrance);
	lua_pushvalue(L, rotations);
	const bool ok = lua_pcall(L, 4, 1, 0) == 0;
	if (!ok) {
		lua_pop(L, 1); // error object
		return pushLegacyCandidateList(L, api, template_id, origin, fixed_rotation);
	}
	if (!lua_istable(L, -1) || lua_objlen(L, -1) != rotation_count) {
		lua_pop(L, 1);
		return pushLegacyCandidateList(L, api, template_id, origin, fixed_rotation);
	}
	const int candidates = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, candidates); index <= count;
			++index) {
		lua_rawgeti(L, candidates, static_cast<lua_Integer>(index));
		if (lua_istable(L, -1)) {
			lua_pushvalue(L, template_id);
			lua_setfield(L, -2, "variant_id");
		}
		lua_pop(L, 1);
	}
	lua_createtable(L, 1, 0);
	const int variants = absoluteIndex(L, -1);
	lua_pushvalue(L, template_id);
	lua_rawseti(L, variants, 1);
	if (!validateCandidates(L, api, candidates, variants, rotations, origin)) {
		lua_pop(L, 1); // variants
		lua_pop(L, 1); // candidates
		return pushLegacyCandidateList(L, api, template_id, origin, fixed_rotation);
	}
	lua_pushvalue(L, candidates);
	return 1;
}

int pushFamilyFallback(lua_State *L, int api, int variants, int origin)
{
	lua_createtable(L, 0, 0);
	const int candidates = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, variants); index <= count;
			++index) {
		lua_rawgeti(L, variants, static_cast<lua_Integer>(index));
		const int variant = absoluteIndex(L, -1);
		if (!callApi(L, api, "house_layout_candidates", {variant, origin}, 1))
			lua_pushnil(L);
		if (lua_istable(L, -1)) {
			const int list = absoluteIndex(L, -1);
			for (std::size_t item = 1, item_count = lua_objlen(L, list);
					item <= item_count; ++item) {
				lua_rawgeti(L, list, static_cast<lua_Integer>(item));
				rawArrayAppend(L, candidates, -1);
				lua_pop(L, 1);
			}
		}
		lua_pop(L, 1); // list
		lua_pop(L, 1); // variant
	}
	lua_pushvalue(L, candidates);
	return 1;
}

int houseLayoutFamilyCandidates(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	const int template_id = 1;
	const int origin = 2;
	pushAlternatives(L, api, template_id);
	const int variants = absoluteIndex(L, -1);
	if (lua_objlen(L, variants) == 1) {
		return callApi(L, api, "house_layout_candidates", {template_id, origin}, 1) ? 1
																					: 0;
	}
	if (!callApi(L, api, "_position", {origin}, 1))
		lua_pushnil(L);
	const bool origin_valid = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!origin_valid || !hasCoreFunction(L, "native_village_compile_layout_variants"))
		return pushFamilyFallback(L, api, variants, origin);

	lua_createtable(L, 0, 0);
	const int inputs = absoluteIndex(L, -1);
	for (std::size_t index = 1, count = lua_objlen(L, variants); index <= count;
			++index) {
		lua_rawgeti(L, variants, static_cast<lua_Integer>(index));
		const int variant = absoluteIndex(L, -1);
		int positions = 0;
		pushTemplatePositions(L, api, variant, &positions);
		const std::size_t position_count = lua_objlen(L, positions);
		if (position_count == 0 || position_count > 64) {
			lua_pop(L, 2); // positions, variant
			return pushFamilyFallback(L, api, variants, origin);
		}
		lua_createtable(L, 0, 3);
		const int input = absoluteIndex(L, -1);
		lua_pushvalue(L, variant);
		lua_setfield(L, input, "id");
		lua_pushvalue(L, positions);
		lua_setfield(L, input, "positions");
		pushEntranceArray(L);
		lua_setfield(L, input, "entrance");
		rawArrayAppend(L, inputs, input);
		lua_pop(L, 2); // input, variant
	}
	pushOriginArray(L, origin);
	const int origin_array = absoluteIndex(L, -1);
	pushRotationsArray(L, {0, 90, 180, 270});
	const int rotations = absoluteIndex(L, -1);

	pushCoreFunction(L, "native_village_compile_layout_variants");
	lua_pushvalue(L, origin_array);
	lua_pushvalue(L, inputs);
	lua_pushvalue(L, rotations);
	const bool ok = lua_pcall(L, 3, 1, 0) == 0;
	if (!ok) {
		lua_pop(L, 1);
		return pushFamilyFallback(L, api, variants, origin);
	}
	if (!validateCandidates(L, api, lua_gettop(L), variants, rotations, origin)) {
		lua_pop(L, 1);
		return pushFamilyFallback(L, api, variants, origin);
	}
	return 1;
}

} // namespace

int ModApiFmMob::l_native_village_register_flexible_layout_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	struct Method
	{
		const char *name;
		lua_CFunction function;
	};
	static constexpr Method methods[] = {
			{"house_layout_alternatives", houseLayoutAlternatives},
			{"house_layout_same_family", houseLayoutSameFamily},
			{"adaptive_house_template", adaptiveHouseTemplate},
			{"house_entrance_position", houseEntrancePosition},
			{"house_layout_candidates", houseLayoutCandidates},
			{"house_layout_family_candidates", houseLayoutFamilyCandidates},
	};
	for (const Method &method : methods) {
		lua_pushvalue(L, api);
		lua_pushcclosure(L, method.function, 1);
		lua_setfield(L, api, method.name);
	}
	return 0;
}
