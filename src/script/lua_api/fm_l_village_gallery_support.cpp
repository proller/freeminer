// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_village_lua_common.h"

#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
using namespace FmVillageLua;

std::string stringValue(lua_State *L, int index)
{
	index = absoluteIndex(L, index);
	if (lua_type(L, index) != LUA_TSTRING)
		return std::string();
	std::size_t length = 0;
	const char *text = lua_tolstring(L, index, &length);
	return text ? std::string(text, length) : std::string();
}

struct Offset
{
	double x, z;
};

bool callCoreResults(
		lua_State *L, const char *name, std::initializer_list<int> arguments, int results)
{
	if (tryCallCore(L, name, arguments, results))
		return true;
	for (int i = 0; i < results; ++i)
		lua_pushnil(L);
	return false;
}

bool truthyField(lua_State *L, int table, const char *name)
{
	lua_getfield(L, table, name);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool apiCallTruthy(
		lua_State *L, int api, const char *name, std::initializer_list<int> arguments)
{
	callApiResults(L, api, name, arguments, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtected(lua_State *L, int position, int actor)
{
	callCoreResults(L, "is_protected", {position, actor}, 1);
	const bool value = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return value;
}

bool isProtectedEmpty(lua_State *L, int position)
{
	lua_pushliteral(L, "");
	const int empty = absoluteIndex(L, -1);
	const bool value = isProtected(L, position, empty);
	lua_pop(L, 1);
	return value;
}

bool safeSolid(lua_State *L, int api, int position)
{
	if (!apiCallTruthy(L, api, "is_safe_node_position", {position}))
		return false;
	callCoreResults(L, "get_node_or_nil", {position}, 1);
	const int node = absoluteIndex(L, -1);
	if (!lua_toboolean(L, node) || !lua_istable(L, node))
		return false;
	const std::string name = stringField(L, node, "name");
	if (name == "ignore")
		return false;
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_getfield(L, node, "name");
	const int name_key = absoluteIndex(L, -1);
	lua_gettable(L, nodes);
	const int def = absoluteIndex(L, -1);
	if (!lua_toboolean(L, def) || !lua_istable(L, def) ||
			!truthyField(L, def, "walkable"))
		return false;
	if (numberFieldOr(L, def, "damage_per_second", 0.0) > 0)
		return false;
	lua_getfield(L, def, "liquidtype");
	const bool liquid_ok =
			lua_isnil(L, -1) || (lua_type(L, -1) == LUA_TSTRING &&
										std::string(lua_tostring(L, -1)) == "none");
	lua_pop(L, 1);
	if (!liquid_ok)
		return false;
	for (const char *group : {"falling_node", "water", "lava"}) {
		lua_pushvalue(L, name_key);
		lua_pushstring(L, group);
		const int group_index = absoluteIndex(L, -1);
		const int name_index = absoluteIndex(L, -2);
		callCoreResults(L, "get_item_group", {name_index, group_index}, 1);
		const double count = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0.0;
		lua_pop(L, 1);
		if (count > 0)
			return false;
	}
	return true;
}

int validateGallerySupportSite(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 5)
		lua_settop(L, 5);
	const int village = 1;
	const int area_id = 2;
	const int brace = 3;
	const int actor = 4;
	const int direction = 5;
	if (!lua_istable(L, village) || lua_type(L, area_id) != LUA_TSTRING ||
			lua_type(L, actor) != LUA_TSTRING || !lua_istable(L, brace)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	Offset anchor{0, 0};
	bool known_anchor = false;
	if (lua_type(L, direction) == LUA_TSTRING) {
		const std::string dir = lua_tostring(L, direction);
		if (dir == "east") {
			anchor = {1, 0};
			known_anchor = true;
		} else if (dir == "west") {
			anchor = {-1, 0};
			known_anchor = true;
		} else if (dir == "north") {
			anchor = {0, -1};
			known_anchor = true;
		} else if (dir == "south") {
			anchor = {0, 1};
			known_anchor = true;
		}
	}
	callApiResults(L, api, "area_for", {village, area_id}, 1);
	const int area = absoluteIndex(L, -1);
	if (!lua_toboolean(L, area) || !lua_istable(L, area) ||
			!stringFieldEquals(L, area, "kind", "stone") ||
			!fieldEqualsValue(L, area, "actor", actor) || !known_anchor) {
		lua_pushboolean(L, 0);
		return 1;
	}
	double bx = 0, by = 0, bz = 0;
	if (!readPosition(L, brace, &bx, &by, &bz)) {
		lua_pushboolean(L, 0);
		return 1;
	}
	pushPosition(L, bx + anchor.x, by, bz + anchor.z);
	const int wall = absoluteIndex(L, -1);
	pushPosition(L, bx, by - 2, bz);
	const int floor = absoluteIndex(L, -1);
	pushPosition(L, bx, by - 1, bz);
	const int feet = absoluteIndex(L, -1);
	pushPosition(L, bx, by + 1, bz);
	const int overhang = absoluteIndex(L, -1);
	pushPosition(L, bx - anchor.x, by - 1, bz - anchor.z);
	const int path = absoluteIndex(L, -1);
	pushPosition(L, bx - anchor.x, by, bz - anchor.z);
	const int path_head = absoluteIndex(L, -1);
	pushPosition(L, bx - anchor.x, by - 2, bz - anchor.z);
	const int path_floor = absoluteIndex(L, -1);
	lua_getfield(L, area, "id");
	const int area_field_id = absoluteIndex(L, -1);
	const int positions[8] = {
			brace, wall, floor, feet, overhang, path, path_head, path_floor};
	for (int position : positions) {
		if (!apiCallTruthy(
					L, api, "in_approved_area", {village, position, area_field_id}) ||
				!apiCallTruthy(L, api, "inside_village", {village, position}) ||
				isProtected(L, position, actor) || isProtectedEmpty(L, position)) {
			lua_pushboolean(L, 0);
			return 1;
		}
	}
	if (!apiCallTruthy(L, api, "is_safe_node_position", {brace})) {
		lua_pushboolean(L, 0);
		return 1;
	}
	callCoreResults(L, "get_node_or_nil", {brace}, 1);
	const int brace_node = absoluteIndex(L, -1);
	const bool have_brace =
			lua_toboolean(L, brace_node) != 0 && lua_istable(L, brace_node);
	const std::string brace_name = have_brace ? stringField(L, brace_node, "name") : "";
	callCoreResults(L, "get_node_or_nil", {feet}, 1);
	const int feet_node = absoluteIndex(L, -1);
	const bool have_feet = lua_toboolean(L, feet_node) != 0 && lua_istable(L, feet_node);
	const std::string feet_name = have_feet ? stringField(L, feet_node, "name") : "";
	callCoreResults(L, "get_node_or_nil", {path}, 1);
	const int path_node = absoluteIndex(L, -1);
	const bool have_path = lua_toboolean(L, path_node) != 0 && lua_istable(L, path_node);
	const std::string path_name = have_path ? stringField(L, path_node, "name") : "";
	callCoreResults(L, "get_node_or_nil", {path_head}, 1);
	const int path_head_node = absoluteIndex(L, -1);
	const bool have_path_head =
			lua_toboolean(L, path_head_node) != 0 && lua_istable(L, path_head_node);
	const std::string path_head_name =
			have_path_head ? stringField(L, path_head_node, "name") : "";
	const bool nodes_ok = have_brace && brace_name == "air" && have_feet &&
						  feet_name == "air" && have_path && path_name == "air" &&
						  have_path_head && path_head_name == "air";
	const bool solid_ok = nodes_ok && safeSolid(L, api, floor) &&
						  safeSolid(L, api, path_floor) && safeSolid(L, api, wall) &&
						  safeSolid(L, api, overhang);
	lua_pushboolean(L, solid_ok ? 1 : 0);
	return 1;
}

struct SupportAnchor
{
	double x;
	double z;
};

bool lookupAnchor(const std::string &name, SupportAnchor *out)
{
	if (name == "east") {
		*out = {1, 0};
		return true;
	}
	if (name == "west") {
		*out = {-1, 0};
		return true;
	}
	if (name == "north") {
		*out = {0, -1};
		return true;
	}
	if (name == "south") {
		*out = {0, 1};
		return true;
	}
	return false;
}

bool parseCoordinate(const std::string &text, double *out)
{
	if (text.empty())
		return false;
	std::size_t index = 0;
	if (text[0] == '-')
		index = 1;
	if (index >= text.size())
		return false;
	for (std::size_t i = index; i < text.size(); ++i) {
		if (!std::isdigit(static_cast<unsigned char>(text[i])))
			return false;
	}
	const long long value = std::strtoll(text.c_str(), nullptr, 10);
	if (value < -300000 || value > 300000)
		return false;
	*out = static_cast<double>(value);
	return true;
}

bool parseCount(const std::string &text, int *out)
{
	if (text.empty())
		return false;
	for (unsigned char c : text) {
		if (!std::isdigit(c))
			return false;
	}
	const long long value = std::strtoll(text.c_str(), nullptr, 10);
	if (value < 1 || value > 8)
		return false;
	*out = static_cast<int>(value);
	return true;
}

int gallerySupportOnCreate(lua_State *L)
{
	const int area_id = lua_upvalueindex(1);
	const int anchor_direction = lua_upvalueindex(2);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	lua_getfield(L, 1, "projects");
	const int projects = absoluteIndex(L, -1);
	int project = 0;
	if (lua_istable(L, projects)) {
		lua_pushvalue(L, 2);
		lua_gettable(L, projects);
		if (lua_toboolean(L, -1) && lua_istable(L, -1))
			project = absoluteIndex(L, -1);
		else
			lua_pop(L, 1);
	}
	if (!project)
		return 0;
	lua_pushvalue(L, area_id);
	lua_setfield(L, project, "gallery_area");
	lua_pushvalue(L, anchor_direction);
	lua_setfield(L, project, "gallery_anchor_direction");
	lua_pushboolean(L, 1);
	return 1;
}

int onModsLoadedGallerySupport(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	lua_getglobal(L, "core");
	const int core = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_nodes");
	const int nodes = absoluteIndex(L, -1);
	lua_getfield(L, core, "registered_items");
	const int items = absoluteIndex(L, -1);
	lua_pushliteral(L, "default:stone");
	lua_gettable(L, nodes);
	const bool have_stone_node = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	lua_pushliteral(L, "default:wood");
	lua_gettable(L, items);
	const bool have_wood_item = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (!have_stone_node || !have_wood_item) {
		lua_pushliteral(L, "warning");
		lua_pushliteral(L,
				"[freeminer_villagers] gallery support unavailable: Default Game stone or wood is not registered");
		callCoreResults(L, "log", {-2, -1}, 0);
		lua_pop(L, 2);
		return 0;
	}
	const char *directions[4] = {"east", "west", "north", "south"};
	for (int a = 0; a < 4; ++a) {
		SupportAnchor anchor{};
		lookupAnchor(directions[a], &anchor);
		for (int p = 0; p < 4; ++p) {
			SupportAnchor path{};
			lookupAnchor(directions[p], &path);
			if (anchor.x * path.x + anchor.z * path.z != 0)
				continue;
			for (int count = 1; count <= 8; ++count) {
				const int loop_top = lua_gettop(L);
				lua_createtable(L, count, 0);
				const int steps = absoluteIndex(L, -1);
				for (int index = 0; index < count; ++index) {
					const double distance = index * 2.0;
					const double px = path.x * distance;
					const double pz = path.z * distance;
					lua_createtable(L, 0, 7);
					const int step = absoluteIndex(L, -1);
					pushPosition(L, px, 0, pz);
					lua_setfield(L, step, "pos");
					pushPosition(L, px + anchor.x, 0, pz + anchor.z);
					lua_setfield(L, step, "support");
					pushPosition(L, px, -2, pz);
					lua_setfield(L, step, "foundation");
					setNumberField(L, step, "max_down", 1);
					setStringField(L, step, "item", "default:wood");
					lua_createtable(L, 0, 1);
					lua_pushliteral(L, "default:wood");
					lua_setfield(L, -2, "name");
					lua_setfield(L, step, "node");
					lua_createtable(L, 0, 1);
					lua_pushliteral(L, "air");
					lua_setfield(L, -2, "name");
					lua_setfield(L, step, "expected");
					lua_rawseti(L, steps, index + 1);
				}
				lua_createtable(L, 0, 3);
				const int def = absoluteIndex(L, -1);
				setNumberField(L, def, "version", 1);
				setStringField(L, def, "title", "Gallery roof braces");
				lua_pushvalue(L, steps);
				lua_setfield(L, def, "steps");
				const std::string template_id = std::string("gallery_braces_") +
												directions[a] + "_" + directions[p] +
												"_" + std::to_string(count);
				lua_pushlstring(L, template_id.data(), template_id.size());
				const int name = absoluteIndex(L, -1);
				callApiResults(L, api, "register_build_template", {name, def}, 2);
				const int register_error = absoluteIndex(L, -1);
				const int registered = absoluteIndex(L, -2);
				if (!lua_toboolean(L, registered)) {
					const std::string error_text = luaValueString(L, register_error);
					const std::string message =
							"[freeminer_villagers] failed to register gallery support: " +
							template_id + ": " + error_text;
					lua_pushliteral(L, "error");
					lua_pushlstring(L, message.data(), message.size());
					callCoreResults(L, "log", {-2, -1}, 0);
					lua_pop(L, 2);
				}
				lua_settop(L, loop_top);
			}
		}
	}
	return 0;
}

std::vector<std::string> splitWhitespace(const std::string &text)
{
	std::vector<std::string> tokens;
	std::size_t index = 0;
	while (index < text.size()) {
		while (index < text.size() &&
				std::isspace(static_cast<unsigned char>(text[index])))
			++index;
		if (index >= text.size())
			break;
		const std::size_t start = index;
		while (index < text.size() &&
				!std::isspace(static_cast<unsigned char>(text[index])))
			++index;
		tokens.push_back(text.substr(start, index - start));
	}
	return tokens;
}

int pushCommandFailure(lua_State *L, const std::string &message)
{
	lua_pushboolean(L, 0);
	lua_pushlstring(L, message.data(), message.size());
	return 2;
}

int gallerySupportCommand(lua_State *L)
{
	const int api = lua_upvalueindex(1);
	if (lua_gettop(L) < 2)
		lua_settop(L, 2);
	const int actor = 1;
	const int param = 2;
	if (lua_type(L, param) != LUA_TSTRING)
		return pushCommandFailure(L, "Invalid brace position, directions, or count");
	const std::vector<std::string> args = splitWhitespace(stringValue(L, param));
	if (args.size() != 8) {
		return pushCommandFailure(L,
				"Usage: /village_gallery_support <village> <stone_area> "
				"<brace_x> <brace_y> <brace_z> <anchor_direction> "
				"<path_direction> <count 1-8>");
	}
	double bx = 0, by = 0, bz = 0;
	int count = 0;
	SupportAnchor anchor{}, path{};
	const bool valid = parseCoordinate(args[2], &bx) && parseCoordinate(args[3], &by) &&
					   parseCoordinate(args[4], &bz) && lookupAnchor(args[5], &anchor) &&
					   lookupAnchor(args[6], &path) &&
					   anchor.x * path.x + anchor.z * path.z == 0 &&
					   parseCount(args[7], &count);
	if (!valid)
		return pushCommandFailure(L, "Invalid brace position, directions, or count");
	pushPosition(L, bx, by, bz);
	const int brace = absoluteIndex(L, -1);
	lua_pushlstring(L, args[0].data(), args[0].size());
	const int village_id = absoluteIndex(L, -1);
	callApiResults(L, api, "get", {village_id}, 2);
	const int load_error = absoluteIndex(L, -1);
	const int village = absoluteIndex(L, -2);
	if (!lua_toboolean(L, village)) {
		lua_pushboolean(L, 0);
		if (lua_toboolean(L, load_error))
			lua_pushvalue(L, load_error);
		else
			lua_pushliteral(L, "Unknown village");
		return 2;
	}
	lua_pushlstring(L, args[1].data(), args[1].size());
	const int area_name = absoluteIndex(L, -1);
	callApiResults(L, api, "area_for", {village, area_name}, 1);
	const int area = absoluteIndex(L, -1);
	if (!lua_toboolean(L, area) || !lua_istable(L, area) ||
			!stringFieldEquals(L, area, "kind", "stone"))
		return pushCommandFailure(L, "Select an approved stone resource area");
	lua_getfield(L, area, "id");
	const int area_id = absoluteIndex(L, -1);
	lua_getfield(L, area, "actor");
	const int area_actor = absoluteIndex(L, -1);
	lua_pushlstring(L, args[5].data(), args[5].size());
	const int anchor_direction = absoluteIndex(L, -1);
	for (int index = 0; index < count; ++index) {
		const int loop_top = lua_gettop(L);
		const double distance = index * 2.0;
		pushPosition(L, bx + path.x * distance, by, bz + path.z * distance);
		const int position = absoluteIndex(L, -1);
		callApiResults(L, api, "validate_gallery_support_site",
				{village, area_id, position, area_actor, anchor_direction}, 1);
		const bool ok = lua_toboolean(L, -1) != 0;
		lua_settop(L, loop_top);
		if (!ok) {
			return pushCommandFailure(L,
					"Each brace must have an air target, stable roof and anchor, and "
					"clear supported walking lane inside the approved area");
		}
	}
	const std::string template_id =
			"gallery_braces_" + args[5] + "_" + args[6] + "_" + std::to_string(count);
	lua_pushlstring(L, template_id.data(), template_id.size());
	const int template_name = absoluteIndex(L, -1);
	lua_pushnumber(L, 0);
	const int zero = absoluteIndex(L, -1);
	callApiResults(L, api, "check_build_site",
			{village, template_name, brace, area_actor, zero}, 2);
	const int clear_reason = absoluteIndex(L, -1);
	const int clear = absoluteIndex(L, -2);
	if (!lua_toboolean(L, clear)) {
		lua_pushboolean(L, 0);
		if (lua_toboolean(L, clear_reason))
			lua_pushvalue(L, clear_reason);
		else
			lua_pushliteral(L, "Gallery support site is unsuitable");
		return 2;
	}
	lua_pushvalue(L, area_id);
	lua_pushvalue(L, anchor_direction);
	lua_pushcclosure(L, gallerySupportOnCreate, 2);
	const int callback = absoluteIndex(L, -1);
	lua_pushliteral(L, "gallery_support");
	const int adapter = absoluteIndex(L, -1);
	callApiResults(L, api, "add_build_project",
			{village_id, template_name, brace, area_actor, zero, callback, adapter}, 2);
	const int project_error = absoluteIndex(L, -1);
	const int job = absoluteIndex(L, -2);
	if (!lua_toboolean(L, job)) {
		lua_pushboolean(L, 0);
		if (lua_toboolean(L, project_error))
			lua_pushvalue(L, project_error);
		else
			lua_pushliteral(L, "Could not queue gallery support");
		return 2;
	}
	callCoreResults(L, "pos_to_string", {brace}, 1);
	const std::string brace_text = luaValueString(L, -1);
	lua_pop(L, 1);
	const std::string actor_text = luaValueString(L, actor);
	const std::string job_text = luaValueString(L, job);
	const std::string message =
			"[fm_villagers] event=gallery_support actor=" + actor_text +
			" village=" + args[0] + " area=" + args[1] +
			" braces=" + std::to_string(count) + " start=" + brace_text;
	lua_pushliteral(L, "action");
	lua_pushlstring(L, message.data(), message.size());
	callCoreResults(L, "log", {-2, -1}, 0);
	lua_pop(L, 2);
	lua_pushboolean(L, 1);
	const std::string success =
			"Gallery support project queued: " + std::to_string(count) +
			" braces, build job " + job_text;
	lua_pushlstring(L, success.data(), success.size());
	return 2;
}

} // namespace

int ModApiFmMob::l_native_village_register_gallery_support_api(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	const int api = 1;
	lua_pushvalue(L, api);
	lua_pushcclosure(L, validateGallerySupportSite, 1);
	lua_setfield(L, api, "validate_gallery_support_site");
	if (hasCoreFunction(L, "register_on_mods_loaded")) {
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_on_mods_loaded");
		lua_remove(L, -2);
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, api);
			lua_pushcclosure(L, onModsLoadedGallerySupport, 1);
			lua_call(L, 1, 0);
		} else {
			lua_pop(L, 1);
		}
	}
	if (hasCoreFunction(L, "register_chatcommand")) {
		lua_createtable(L, 0, 4);
		const int command = absoluteIndex(L, -1);
		lua_pushliteral(L,
				"<village> <stone_area> <brace_x> <brace_y> <brace_z> <anchor_direction> <path_direction> <count>");
		lua_setfield(L, command, "params");
		lua_pushliteral(
				L, "Queue a bounded line of timber braces in an existing stone gallery");
		lua_setfield(L, command, "description");
		lua_createtable(L, 0, 1);
		lua_pushboolean(L, 1);
		lua_setfield(L, -2, "server");
		lua_setfield(L, command, "privs");
		lua_pushvalue(L, api);
		lua_pushcclosure(L, gallerySupportCommand, 1);
		lua_setfield(L, command, "func");
		lua_getglobal(L, "core");
		lua_getfield(L, -1, "register_chatcommand");
		lua_remove(L, -2);
		lua_pushliteral(L, "village_gallery_support");
		lua_pushvalue(L, command);
		lua_call(L, 2, 0);
	}
	return 0;
}
