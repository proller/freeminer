// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <new>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
constexpr const char *GRAPH_METATABLE = "freeminer.earth_mob_route_graph";
constexpr const char *GRAPH_CACHE = "freeminer.earth_mob_route_graph_cache";
constexpr size_t MAX_ANCHORS = 4096;
constexpr size_t MAX_LINKS = 65536;
constexpr size_t MAX_ROUTES = 64;
constexpr size_t MAX_ROUTE_LINKS = 512;

struct Anchor
{
	std::vector<std::string> routes;
	std::string node;
	int layer = 0;
	bool valid_layer = false;
	bool valid_pos = false;
	double x = 0, y = 0, z = 0;
};

struct Graph
{
	std::vector<std::vector<std::string>> links;
	std::unordered_map<std::string, std::vector<size_t>> routes;
	std::unordered_set<std::string> conflicts;
	std::map<std::pair<std::vector<std::string>, size_t>,
			std::unordered_map<std::string, size_t>>
			distances;
};

std::string stringField(lua_State *L, int index, const char *name)
{
	lua_getfield(L, index, name);
	std::string value;
	if (lua_type(L, -1) == LUA_TSTRING) {
		size_t len;
		const char *str = lua_tolstring(L, -1, &len);
		value.assign(str, len);
	}
	lua_pop(L, 1);
	return value;
}

std::vector<Anchor> readAnchors(lua_State *L, int index)
{
	std::vector<Anchor> anchors;
	const size_t count = std::min<size_t>(lua_objlen(L, index), MAX_ANCHORS);
	anchors.reserve(count);
	size_t route_budget = MAX_LINKS * 4;
	for (size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, index, i);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		lua_getfield(L, -1, "anchor");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 2);
			continue;
		}
		const int table = lua_gettop(L);
		Anchor anchor;
		anchor.node = stringField(L, table, "source_node_id");
		lua_getfield(L, table, "route_layer");
		if (lua_type(L, -1) == LUA_TNUMBER) {
			const double layer = lua_tonumber(L, -1);
			if (std::isfinite(layer) && layer >= -5 && layer <= 5 &&
					std::floor(layer) == layer) {
				anchor.layer = static_cast<int>(layer);
				anchor.valid_layer = true;
			}
		}
		lua_pop(L, 1);
		lua_getfield(L, table, "pos");
		if (lua_istable(L, -1)) {
			bool valid = true;
			double *axes[] = {&anchor.x, &anchor.y, &anchor.z};
			const char *names[] = {"x", "y", "z"};
			for (int axis = 0; axis < 3; ++axis) {
				lua_getfield(L, -1, names[axis]);
				if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
					valid = false;
				else
					*axes[axis] = lua_tonumber(L, -1);
				lua_pop(L, 1);
			}
			anchor.valid_pos = valid;
		}
		lua_pop(L, 1);
		lua_getfield(L, table, "connected_routes");
		if (lua_istable(L, -1)) {
			const size_t routes = std::min<size_t>(lua_objlen(L, -1), route_budget);
			route_budget -= routes;
			for (size_t j = 1; j <= routes; ++j) {
				lua_rawgeti(L, -1, j);
				if (lua_type(L, -1) == LUA_TSTRING) {
					size_t len;
					const char *str = lua_tolstring(L, -1, &len);
					anchor.routes.emplace_back(str, len);
				}
				lua_pop(L, 1);
			}
		} else if (route_budget && (lua_isnil(L, -1) || !lua_toboolean(L, -1))) {
			std::string route = stringField(L, table, "route_id");
			if (!route.empty()) {
				anchor.routes.push_back(std::move(route));
				--route_budget;
			}
		}
		lua_pop(L, 1);
		anchors.push_back(std::move(anchor));
		lua_pop(L, 2);
	}
	return anchors;
}

void addLink(Graph &graph, const std::vector<std::string> &routes, size_t &count)
{
	if (routes.size() < 2 || count >= MAX_LINKS)
		return;
	const size_t link = graph.links.size();
	graph.links.push_back(routes);
	for (const auto &route : routes) {
		auto &attached = graph.routes[route];
		if (attached.size() < MAX_ROUTE_LINKS && count < MAX_LINKS) {
			attached.push_back(link);
			++count;
		}
	}
}

void buildGraph(Graph &graph, const std::vector<Anchor> &anchors)
{
	std::unordered_map<std::string, int> route_layers;
	for (const auto &anchor : anchors) {
		if (!anchor.valid_layer)
			continue;
		for (const auto &route : anchor.routes) {
			auto inserted = route_layers.emplace(route, anchor.layer);
			if (!inserted.second && inserted.first->second != anchor.layer)
				graph.conflicts.insert(route);
		}
	}
	struct LayerAnchor
	{
		const Anchor *anchor;
		std::vector<std::string> routes;
	};
	std::map<std::string, std::vector<LayerAnchor>> nodes;
	size_t count = 0;
	for (const auto &anchor : anchors) {
		if (count >= MAX_LINKS)
			break;
		std::vector<std::string> junction, attachable;
		std::unordered_set<std::string> seen;
		for (const auto &route : anchor.routes) {
			if (!graph.conflicts.count(route) && seen.insert(route).second &&
					junction.size() < MAX_ROUTES && count + junction.size() < MAX_LINKS)
				junction.push_back(route);
		}
		for (const auto &route : junction) {
			const auto found = graph.routes.find(route);
			if ((found == graph.routes.end() || found->second.size() < MAX_ROUTE_LINKS) &&
					count + attachable.size() < MAX_LINKS)
				attachable.push_back(route);
		}
		if (!anchor.node.empty() && anchor.valid_layer && !junction.empty())
			nodes[anchor.node].push_back({&anchor, junction});
		addLink(graph, attachable, count);
	}
	for (const auto &node : nodes) {
		const auto &layers = node.second;
		for (size_t i = 0; i < layers.size(); ++i) {
			for (size_t j = i + 1; j < layers.size() && count < MAX_LINKS; ++j) {
				const Anchor &a = *layers[i].anchor, &b = *layers[j].anchor;
				if (!a.valid_pos || !b.valid_pos || a.layer == b.layer || a.x != b.x ||
						a.z != b.z || std::abs(a.y - b.y) > 1)
					continue;
				std::vector<std::string> combined = layers[i].routes;
				std::unordered_set<std::string> seen(combined.begin(), combined.end());
				for (const auto &route : layers[j].routes) {
					if (combined.size() < MAX_ROUTES && seen.insert(route).second)
						combined.push_back(route);
				}
				addLink(graph, combined, count);
			}
		}
	}
}

int gcGraph(lua_State *L)
{
	auto *graph = static_cast<Graph *>(luaL_testudata(L, 1, GRAPH_METATABLE));
	if (graph)
		graph->~Graph();
	return 0;
}

Graph *getGraph(lua_State *L, int index)
{
	lua_getfield(L, LUA_REGISTRYINDEX, GRAPH_CACHE);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_newtable(L);
		lua_pushliteral(L, "k");
		lua_setfield(L, -2, "__mode");
		lua_setmetatable(L, -2);
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_REGISTRYINDEX, GRAPH_CACHE);
	}
	const int cache = lua_gettop(L);
	lua_pushvalue(L, index);
	lua_rawget(L, cache);
	auto *graph = static_cast<Graph *>(luaL_testudata(L, -1, GRAPH_METATABLE));
	if (graph) {
		lua_pop(L, 2);
		return graph;
	}
	lua_pop(L, 1);
	void *storage = lua_newuserdata(L, sizeof(Graph));
	graph = new (storage) Graph();
	if (luaL_newmetatable(L, GRAPH_METATABLE)) {
		lua_pushcfunction(L, gcGraph);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	buildGraph(*graph, readAnchors(L, index));
	lua_pushvalue(L, index);
	lua_pushvalue(L, -2);
	lua_rawset(L, cache);
	lua_pop(L, 2);
	return graph;
}

size_t routeLimit(lua_State *L, int index, size_t fallback)
{
	const double value = lua_isnumber(L, index) ? lua_tonumber(L, index) : fallback;
	if (!std::isfinite(value))
		return fallback;
	return static_cast<size_t>(std::max(1.0, std::min(4096.0, std::floor(value))));
}

std::unordered_map<std::string, size_t> search(const Graph &graph,
		const std::vector<std::string> &starts, size_t limit, bool require_graph)
{
	std::unordered_map<std::string, size_t> distance;
	std::vector<std::string> queue;
	for (const auto &route : starts) {
		if ((!require_graph || graph.routes.count(route)) &&
				distance.emplace(route, 0).second)
			queue.push_back(route);
	}
	std::vector<bool> expanded(graph.links.size(), false);
	for (size_t head = 0; head < queue.size() && head < limit; ++head) {
		auto found = graph.routes.find(queue[head]);
		if (found == graph.routes.end())
			continue;
		const size_t next = distance.at(queue[head]) + 1;
		for (size_t link : found->second) {
			if (expanded[link])
				continue;
			expanded[link] = true;
			for (const auto &route : graph.links[link]) {
				if (queue.size() < limit && distance.emplace(route, next).second)
					queue.push_back(route);
			}
		}
	}
	return distance;
}
} // namespace

int ModApiFmMob::l_native_earth_mob_route_graph_compute(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	if (lua_type(L, 2) != LUA_TSTRING) {
		lua_pushnil(L);
		return 1;
	}
	size_t length;
	const char *text = lua_tolstring(L, 2, &length);
	const std::string start(text, length);
	Graph *graph = getGraph(L, 1);
	lua_newtable(L);
	if (!graph->conflicts.count(start)) {
		for (const auto &entry : search(*graph, {start}, routeLimit(L, 3, 512), false)) {
			lua_pushlstring(L, entry.first.data(), entry.first.size());
			lua_pushboolean(L, true);
			lua_rawset(L, -3);
		}
	}
	return 1;
}

int ModApiFmMob::l_native_earth_mob_route_graph_distances(lua_State *L)
{
	if (!lua_istable(L, 1) || !lua_istable(L, 2)) {
		lua_pushnil(L);
		return 1;
	}
	std::set<std::string> unique;
	const size_t count = std::min<size_t>(lua_objlen(L, 2), 4096);
	for (size_t i = 1; i <= count; ++i) {
		lua_rawgeti(L, 2, i);
		if (lua_type(L, -1) == LUA_TSTRING) {
			size_t length;
			const char *str = lua_tolstring(L, -1, &length);
			if (length)
				unique.emplace(str, length);
		}
		lua_pop(L, 1);
	}
	if (unique.empty()) {
		lua_pushnil(L);
		return 1;
	}
	Graph *graph = getGraph(L, 1);
	const auto key =
			std::make_pair(std::vector<std::string>(unique.begin(), unique.end()),
					routeLimit(L, 3, 2048));
	auto found = graph->distances.find(key);
	if (found == graph->distances.end()) {
		if (graph->distances.size() >= 64)
			graph->distances.erase(graph->distances.begin());
		found = graph->distances.emplace(key, search(*graph, key.first, key.second, true))
						.first;
	}
	lua_newtable(L);
	for (const auto &entry : found->second) {
		lua_pushlstring(L, entry.first.data(), entry.first.size());
		lua_pushinteger(L, entry.second);
		lua_rawset(L, -3);
	}
	return 1;
}

namespace
{
constexpr size_t MAX_CACHED_SCAN = 16384;
constexpr size_t DISTANCE_BANDS = 8;

struct Point
{
	double x = 0, y = 0, z = 0;
	bool valid = false;
};

Point readPoint(lua_State *L, int index)
{
	Point point;
	if (!lua_istable(L, index))
		return point;
	index = index < 0 ? lua_gettop(L) + index + 1 : index;
	lua_getfield(L, index, "pos");
	const bool has_nested = lua_istable(L, -1);
	if (has_nested)
		index = lua_gettop(L);
	else
		lua_pop(L, 1);
	point.valid = true;
	double *axes[] = {&point.x, &point.y, &point.z};
	const char *names[] = {"x", "y", "z"};
	for (int i = 0; i < 3; ++i) {
		lua_getfield(L, index, names[i]);
		if (lua_type(L, -1) != LUA_TNUMBER || !std::isfinite(lua_tonumber(L, -1)))
			point.valid = false;
		else
			*axes[i] = lua_tonumber(L, -1);
		lua_pop(L, 1);
	}
	if (has_nested)
		lua_pop(L, 1);
	return point;
}

double squaredDistance(const Point &a, const Point &b)
{
	if (!a.valid || !b.valid)
		return std::numeric_limits<double>::infinity();
	const double x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return x * x + y * y + z * z;
}

bool scalarField(lua_State *L, int table, const char *name, std::string &value)
{
	lua_getfield(L, table, name);
	bool valid = lua_type(L, -1) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER;
	if (valid) {
		size_t len;
		const char *text = lua_tolstring(L, -1, &len);
		value.append(text, len);
	}
	lua_pop(L, 1);
	return valid;
}

bool sourceKey(lua_State *L, int anchor, std::string &key)
{
	std::string type;
	if (!scalarField(L, anchor, "kind", key) ||
			!scalarField(L, anchor, "source_type", type))
		return false;
	key += ':';
	key += type;
	key += ':';
	if (!scalarField(L, anchor, "source_id", key))
		return false;
	if (type != "n") {
		lua_getfield(L, anchor, "pos");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			return false;
		}
		const int pos = lua_gettop(L);
		for (const char *axis : {"x", "y", "z"}) {
			key += ':';
			if (!scalarField(L, pos, axis, key)) {
				lua_pop(L, 1);
				return false;
			}
		}
		lua_pop(L, 1);
	}
	return true;
}

bool parseBatchKey(const std::string &key, Point &pos)
{
	const char *cursor = key.c_str();
	double *axes[] = {&pos.x, &pos.y, &pos.z};
	for (int axis = 0; axis < 3; ++axis) {
		const char *start = cursor;
		if (*cursor == '-')
			++cursor;
		if (*cursor < '0' || *cursor > '9')
			return false;
		while (*cursor >= '0' && *cursor <= '9')
			++cursor;
		const std::string number(start, cursor);
		char *end = nullptr;
		*axes[axis] = std::strtod(number.c_str(), &end);
		if (!end || *end || !std::isfinite(*axes[axis]))
			return false;
		if (axis < 2) {
			if (*cursor++ != ':')
				return false;
		} else if (*cursor) {
			return false;
		}
	}
	pos.valid = true;
	return true;
}

double batchDistance(const std::string &key, const Point &center, double size)
{
	Point minimum;
	if (!center.valid || !parseBatchKey(key, minimum))
		return std::numeric_limits<double>::infinity();
	const double values[] = {center.x, center.y, center.z};
	const double starts[] = {minimum.x, minimum.y, minimum.z};
	double distance = 0;
	for (int axis = 0; axis < 3; ++axis) {
		const double delta = values[axis] < starts[axis] ? starts[axis] - values[axis]
							 : values[axis] > starts[axis] + size
									 ? values[axis] - starts[axis] - size
									 : 0;
		distance += delta * delta;
	}
	return distance;
}

struct Candidate
{
	std::string key;
	double distance;
	int anchor_index;
};

bool candidateLess(const Candidate &a, const Candidate &b)
{
	return a.distance != b.distance ? a.distance < b.distance : a.key < b.key;
}

struct Collector
{
	lua_State *L;
	int counts;
	int anchors;
	Point center;
	size_t scanned = 0;
	std::unordered_set<std::string> seen;
	std::vector<Candidate> candidates;

	void add(int anchor, const std::string &key)
	{
		if (scanned >= MAX_CACHED_SCAN)
			return;
		++scanned;
		if (!lua_istable(L, anchor) || key.empty())
			return;
		lua_getfield(L, anchor, "kind");
		const bool street = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
		lua_pop(L, 1);
		lua_getfield(L, anchor, "route_id");
		const bool route_id = lua_type(L, -1) == LUA_TSTRING;
		lua_pop(L, 1);
		lua_getfield(L, anchor, "connected_routes");
		const bool connected = lua_istable(L, -1);
		lua_pop(L, 1);
		if (!street || (!route_id && !connected))
			return;
		lua_pushlstring(L, key.data(), key.size());
		lua_rawget(L, counts);
		const bool unique = lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) == 1;
		lua_pop(L, 1);
		if (!unique || !seen.insert(key).second)
			return;
		const int slot = static_cast<int>(candidates.size() + 1);
		lua_pushvalue(L, anchor);
		lua_rawseti(L, anchors, slot);
		candidates.push_back({key, squaredDistance(center, readPoint(L, anchor)), slot});
	}
};
} // namespace

int ModApiFmMob::l_native_earth_mob_anchor_source_key(lua_State *L)
{
	if (!lua_istable(L, 1)) {
		lua_pushnil(L);
		return 1;
	}
	std::string key;
	std::string source_type;
	if (!scalarField(L, 1, "kind", key) || key.empty() ||
			!scalarField(L, 1, "source_type", source_type) || source_type.empty()) {
		lua_pushnil(L);
		return 1;
	}
	key += ':';
	key += source_type;
	key += ':';
	if (!scalarField(L, 1, "source_id", key)) {
		lua_pushnil(L);
		return 1;
	}
	if (source_type != "n") {
		lua_getfield(L, 1, "pos");
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return 1;
		}
		const int pos = lua_gettop(L);
		for (const char *axis : {"x", "y", "z"}) {
			key += ':';
			if (!scalarField(L, pos, axis, key)) {
				lua_pop(L, 1);
				lua_pushnil(L);
				return 1;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushlstring(L, key.data(), key.size());
	return 1;
}

int ModApiFmMob::l_native_earth_mob_anchor_source_count(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING) {
		lua_pushinteger(L, 0);
		return 1;
	}
	lua_pushvalue(L, 2);
	lua_rawget(L, 1);
	const lua_Integer count = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	lua_pushinteger(L, count);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_anchor_source_count_adjust(lua_State *L)
{
	if (!lua_istable(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_isnumber(L, 3)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	const lua_Integer delta = lua_tointeger(L, 3);
	lua_pushvalue(L, 2);
	lua_rawget(L, 1);
	const lua_Integer previous = lua_isnumber(L, -1) ? lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	const lua_Integer updated = std::max<lua_Integer>(0, previous + delta);
	lua_pushvalue(L, 2);
	if (updated == 0)
		lua_pushnil(L);
	else
		lua_pushinteger(L, updated);
	lua_rawset(L, 1);
	lua_pushinteger(L, updated);
	return 1;
}

int ModApiFmMob::l_native_earth_mob_route_graph_collect(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_checktype(L, 2, LUA_TTABLE);
	luaL_checktype(L, 3, LUA_TTABLE);
	const double limit_number = lua_isnumber(L, 4) ? lua_tonumber(L, 4) : 1024;
	const size_t limit = std::isfinite(limit_number)
								 ? static_cast<size_t>(std::max(0.0,
										   std::min(4096.0, std::floor(limit_number))))
								 : 0;
	const double chunk_number = lua_isnumber(L, 6) ? lua_tonumber(L, 6) : 80;
	const double chunk_size =
			std::isfinite(chunk_number) ? std::max(16.0, std::floor(chunk_number)) : 80;
	const double band_number = lua_isnumber(L, 7) ? lua_tonumber(L, 7) : 128;
	const double band_size =
			std::isfinite(band_number)
					? std::max(128.0, std::min(2048.0, std::floor(band_number)))
					: 128;
	if (limit == 0) {
		lua_newtable(L);
		return 1;
	}
	const Point center = readPoint(L, 5);
	lua_newtable(L);
	const int anchor_table = lua_gettop(L);
	Collector collector{L, 3, anchor_table, center};
	const size_t local_count = std::min<size_t>(lua_objlen(L, 1), MAX_CACHED_SCAN);
	for (size_t i = 1; i <= local_count; ++i) {
		lua_rawgeti(L, 1, i);
		if (lua_istable(L, -1)) {
			const int entry = lua_gettop(L);
			const std::string key = stringField(L, entry, "key");
			lua_getfield(L, entry, "anchor");
			collector.add(lua_gettop(L), key);
			lua_pop(L, 1);
		} else {
			++collector.scanned;
		}
		lua_pop(L, 1);
	}
	struct Batch
	{
		std::string key;
		double distance;
		bool processed = false;
	};
	std::vector<Batch> batches;
	lua_pushnil(L);
	while (lua_next(L, 2)) {
		if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1)) {
			size_t length;
			const char *key = lua_tolstring(L, -2, &length);
			std::string value(key, length);
			batches.push_back({value, batchDistance(value, center, chunk_size)});
		}
		lua_pop(L, 1);
	}
	std::sort(batches.begin(), batches.end(), [](const Batch &a, const Batch &b) {
		return a.distance != b.distance ? a.distance < b.distance : a.key < b.key;
	});
	auto scanBatch = [&](const Batch &batch, size_t budget) {
		lua_pushlstring(L, batch.key.data(), batch.key.size());
		lua_rawget(L, 2);
		const int table = lua_gettop(L);
		const size_t count = lua_objlen(L, table);
		size_t scanned = 0;
		for (size_t i = 1;
				i <= count && scanned < budget && collector.scanned < MAX_CACHED_SCAN;
				++i) {
			lua_rawgeti(L, table, i);
			std::string key;
			if (lua_istable(L, -1) && sourceKey(L, lua_gettop(L), key))
				collector.add(lua_gettop(L), key);
			else
				++collector.scanned;
			lua_pop(L, 1);
			++scanned;
		}
		lua_pop(L, 1);
		return scanned;
	};
	for (size_t band = 0; band < DISTANCE_BANDS && collector.scanned < MAX_CACHED_SCAN;
			++band) {
		const double minimum = band * band_size, maximum = (band + 1) * band_size;
		size_t scanned = 0;
		for (auto &batch : batches) {
			if (scanned >= MAX_CACHED_SCAN / DISTANCE_BANDS ||
					collector.scanned >= MAX_CACHED_SCAN)
				break;
			if (batch.distance >= minimum * minimum &&
					batch.distance < maximum * maximum) {
				batch.processed = true;
				scanned += scanBatch(batch, MAX_CACHED_SCAN / DISTANCE_BANDS - scanned);
			}
		}
	}
	for (const auto &batch : batches) {
		if (collector.scanned >= MAX_CACHED_SCAN)
			break;
		if (!batch.processed)
			scanBatch(batch, MAX_CACHED_SCAN - collector.scanned);
	}
	std::sort(collector.candidates.begin(), collector.candidates.end(), candidateLess);
	std::vector<Candidate> selected;
	std::unordered_set<std::string> selected_keys;
	const size_t band_limit = (limit + DISTANCE_BANDS - 1) / DISTANCE_BANDS;
	for (size_t band = 0; band < DISTANCE_BANDS && selected.size() < limit; ++band) {
		const double minimum = band * band_size, maximum = (band + 1) * band_size;
		size_t count = 0;
		for (const auto &entry : collector.candidates) {
			if (count >= band_limit || selected.size() >= limit)
				break;
			if (entry.distance >= minimum * minimum &&
					entry.distance < maximum * maximum) {
				selected.push_back(entry);
				selected_keys.insert(entry.key);
				++count;
			}
		}
	}
	for (const auto &entry : collector.candidates) {
		if (selected.size() >= limit)
			break;
		if (selected_keys.insert(entry.key).second)
			selected.push_back(entry);
	}
	std::sort(selected.begin(), selected.end(), candidateLess);
	lua_createtable(L, selected.size(), 0);
	for (size_t i = 0; i < selected.size(); ++i) {
		lua_createtable(L, 0, 2);
		lua_pushlstring(L, selected[i].key.data(), selected[i].key.size());
		lua_setfield(L, -2, "key");
		lua_rawgeti(L, anchor_table, selected[i].anchor_index);
		lua_setfield(L, -2, "anchor");
		lua_rawseti(L, -2, i + 1);
	}
	return 1;
}
