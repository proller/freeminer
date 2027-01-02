// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "test.h"
#include "lua_api/fm_l_mob.h"
#include "server/fm_earth_venue.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

class TestFmEarthVenue : public TestBase
{
public:
	TestFmEarthVenue() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmEarthVenue"; }

	void runTests(IGameDef *) override
	{
		TEST(testKindAndRadiusBoundaries);
		TEST(testIntOverflowSafety);
		TEST(testRouteFallback);
		TEST(testRouteMatches);
		TEST(testOpenings);
		TEST(testInputOrder);
		TEST(testMalformedInputs);
		TEST(testDuplicateInputs);
		TEST(testBindingAnchorShapes);
	}

private:
	static fm_earth_venue::Anchor anchor(int kind, int x, int y, int z)
	{
		fm_earth_venue::Anchor result;
		result.kind = kind;
		result.pos = v3pos_t(
				static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z));
		return result;
	}

	static fm_earth_venue::Query query(int kind, int x, int y, int z, int radius)
	{
		fm_earth_venue::Query result;
		result.kind = kind;
		result.center = v3pos_t(
				static_cast<pos_t>(x), static_cast<pos_t>(y), static_cast<pos_t>(z));
		result.radius = radius;
		return result;
	}

	static std::vector<std::size_t> run(
			const std::vector<fm_earth_venue::Anchor> &anchors,
			const fm_earth_venue::Query &value)
	{
		std::string error;
		const auto matches = fm_earth_venue::filter(anchors, value, &error);
		UASSERT(matches);
		UASSERT(error.empty());
		return *matches;
	}

	static std::string run_error(const std::vector<fm_earth_venue::Anchor> &anchors,
			const fm_earth_venue::Query &value)
	{
		std::string error;
		const auto matches = fm_earth_venue::filter(anchors, value, &error);
		UASSERT(!matches);
		UASSERT(!error.empty());
		return error;
	}

	static std::string repeat(const char *unit, std::size_t count)
	{
		std::string result;
		for (std::size_t i = 0; i < count; ++i)
			result.append(unit);
		return result;
	}

	void testKindAndRadiusBoundaries()
	{
		std::vector<fm_earth_venue::Anchor> anchors = {
				anchor(1, 0, 0, 0),
				anchor(2, 0, 0, 0),
				anchor(1, 0, 0, 3),
				anchor(1, 0, 3, 4),
				anchor(1, 5, 0, 0),
		};
		UASSERT(run(anchors, query(1, 0, 0, 0, 5)) ==
				(std::vector<std::size_t>{1, 3, 4, 5}));
		UASSERT(run(anchors, query(1, 0, 0, 0, 4)) == (std::vector<std::size_t>{1, 3}));
		UASSERT(run(anchors, query(1, 0, 0, 0, 0)) == (std::vector<std::size_t>{1}));

		std::vector<fm_earth_venue::Anchor> edge_kinds = {
				anchor(0, 0, 0, 0),
				anchor(32, 0, 0, 0),
		};
		UASSERT(run(edge_kinds, query(0, 0, 0, 0, 0)) == (std::vector<std::size_t>{1}));
		UASSERT(run(edge_kinds, query(32, 0, 0, 0, 0)) == (std::vector<std::size_t>{2}));

		UASSERT(run(edge_kinds, query(32, 0, 0, 0, 4096)) ==
				(std::vector<std::size_t>{2}));
		UASSERT(run_error(edge_kinds, query(32, 0, 0, 0, 4097)) == "invalid_radius");
		UASSERT(run_error(edge_kinds, query(-1, 0, 0, 0, 0)) == "invalid_kind");
		UASSERT(run_error(edge_kinds, query(33, 0, 0, 0, 0)) == "invalid_kind");

		std::vector<fm_earth_venue::Anchor> invalid_anchor = {anchor(33, 0, 0, 0)};
		UASSERT(run_error(invalid_anchor, query(1, 0, 0, 0, 0)) == "invalid_anchor_kind");
	}

	void testIntOverflowSafety()
	{
		const int pos_max = std::numeric_limits<pos_t>::max();
		const int pos_min = std::numeric_limits<pos_t>::min();
		std::vector<fm_earth_venue::Anchor> extremes = {
				anchor(1, pos_max, 0, 0),
				anchor(1, pos_min, 0, 0),
		};
		// A naive narrow subtraction would wrap to one node and match the radius.
		UASSERT(run(extremes, query(1, pos_min, 0, 0, 4096)) ==
				(std::vector<std::size_t>{2}));

		std::vector<fm_earth_venue::Anchor> near_max = {
				anchor(1, pos_max, pos_max, pos_max),
				anchor(1, pos_max - 7, pos_max - 7, pos_max - 7),
		};
		UASSERT(run(near_max, query(1, pos_max - 7, pos_max - 7, pos_max - 7, 13)) ==
				(std::vector<std::size_t>{1, 2}));
		UASSERT(run(near_max, query(1, pos_max - 7, pos_max - 7, pos_max - 7, 12)) ==
				(std::vector<std::size_t>{2}));
	}

	void testRouteFallback()
	{
		std::vector<fm_earth_venue::Anchor> anchors = {anchor(1, 0, 0, 0)};
		anchors[0].route_id = "market";

		fm_earth_venue::Query plain = query(1, 0, 0, 0, 0);
		UASSERT(run(anchors, plain) == (std::vector<std::size_t>{1}));
		plain.has_component = true;
		UASSERT(run(anchors, plain) == (std::vector<std::size_t>{1}));

		fm_earth_venue::Query unmatched = query(1, 0, 0, 0, 0);
		unmatched.has_component = true;
		unmatched.component = {"other"};
		UASSERT(run(anchors, unmatched).empty());
	}

	void testRouteMatches()
	{
		fm_earth_venue::Anchor venue = anchor(1, 0, 0, 0);
		venue.route_id = "market";
		venue.connected_routes = {"tavern", "well"};
		std::vector<fm_earth_venue::Anchor> anchors = {venue};

		for (const char *route : {"market", "tavern", "well"}) {
			fm_earth_venue::Query selected = query(1, 0, 0, 0, 0);
			selected.has_component = true;
			selected.component = {route};
			UASSERT(run(anchors, selected) == (std::vector<std::size_t>{1}));
		}

		fm_earth_venue::Query missing = query(1, 0, 0, 0, 0);
		missing.has_component = true;
		missing.component = {"forge"};
		UASSERT(run(anchors, missing).empty());

		venue.route_id.clear();
		venue.connected_routes = {"harbor"};
		anchors[0] = venue;
		fm_earth_venue::Query harbor = query(1, 0, 0, 0, 0);
		harbor.has_component = true;
		harbor.component = {"harbor"};
		UASSERT(run(anchors, harbor) == (std::vector<std::size_t>{1}));
	}

	void testOpenings()
	{
		fm_earth_venue::Anchor missing = anchor(1, 0, 0, 0);
		fm_earth_venue::Anchor always = anchor(1, 0, 0, 0);
		always.opening_hours = "24/7";
		fm_earth_venue::Anchor scheduled = anchor(1, 0, 0, 0);
		scheduled.opening_hours = "Mo-Fr 09:00-17:00";
		std::vector<fm_earth_venue::Anchor> anchors = {missing, always, scheduled};

		fm_earth_venue::Query open = query(1, 0, 0, 0, 0);
		open.check_open = true;
		open.day = 0;
		open.timeofday = 0.5;
		open.weekday_origin = 0;
		UASSERT(run(anchors, open) == (std::vector<std::size_t>{1, 2, 3}));

		fm_earth_venue::Query closed = open;
		closed.timeofday = 0.25;
		UASSERT(run(anchors, closed) == (std::vector<std::size_t>{1, 2}));

		fm_earth_venue::Query disabled = closed;
		disabled.check_open = false;
		UASSERT(run(anchors, disabled) == (std::vector<std::size_t>{1, 2, 3}));
	}

	void testInputOrder()
	{
		std::vector<fm_earth_venue::Anchor> anchors = {
				anchor(1, 0, 0, 0),
				anchor(2, 0, 0, 0),
				anchor(1, 0, 0, 1),
				anchor(1, 1, 0, 0),
				anchor(1, 2, 0, 0),
		};
		UASSERT(run(anchors, query(1, 0, 0, 0, 2)) ==
				(std::vector<std::size_t>{1, 3, 4, 5}));
	}

	void testMalformedInputs()
	{
		std::vector<fm_earth_venue::Anchor> anchors = {anchor(1, 0, 0, 0)};
		fm_earth_venue::Query valid = query(1, 0, 0, 0, 0);

		std::vector<fm_earth_venue::Anchor> too_many(65);
		for (auto &entry : too_many)
			entry = anchor(1, 0, 0, 0);
		UASSERT(run_error(too_many, valid) == "too_many_entries");

		fm_earth_venue::Query value = valid;
		value.radius = -1;
		UASSERT(run_error(anchors, value) == "invalid_radius");
		value = valid;
		value.day = -1;
		UASSERT(run_error(anchors, value) == "invalid_day");
		value = valid;
		value.day = fm_earth_venue::max_day + 1;
		UASSERT(run_error(anchors, value) == "invalid_day");
		value = valid;
		value.timeofday = std::numeric_limits<double>::quiet_NaN();
		UASSERT(run_error(anchors, value) == "invalid_timeofday");
		value = valid;
		value.timeofday = std::numeric_limits<double>::infinity();
		UASSERT(run_error(anchors, value) == "invalid_timeofday");
		value = valid;
		value.timeofday = -0.01;
		UASSERT(run_error(anchors, value) == "invalid_timeofday");
		value = valid;
		value.timeofday = 1.01;
		UASSERT(run_error(anchors, value) == "invalid_timeofday");
		value = valid;
		value.weekday_origin = 7;
		UASSERT(run_error(anchors, value) == "invalid_weekday_origin");
		value = valid;
		value.weekday_origin = -1;
		UASSERT(run_error(anchors, value) == "invalid_weekday_origin");

		fm_earth_venue::Anchor long_route = anchor(1, 0, 0, 0);
		long_route.route_id = repeat("a", fm_earth_venue::max_route_id_length + 1);
		UASSERT(run_error({long_route}, valid) == "route_id_too_long");

		fm_earth_venue::Anchor long_opening = anchor(1, 0, 0, 0);
		long_opening.opening_hours =
				repeat("a", fm_earth_venue::max_opening_hours_length + 1);
		UASSERT(run_error({long_opening}, valid) == "opening_hours_too_long");

		fm_earth_venue::Anchor many_connected = anchor(1, 0, 0, 0);
		for (std::size_t i = 0; i <= fm_earth_venue::max_connected_routes; ++i)
			many_connected.connected_routes.push_back("r" + std::to_string(i));
		UASSERT(run_error({many_connected}, valid) == "too_many_connected_routes");

		fm_earth_venue::Anchor long_connected = anchor(1, 0, 0, 0);
		long_connected.connected_routes = {
				repeat("a", fm_earth_venue::max_route_id_length + 1)};
		UASSERT(run_error({long_connected}, valid) == "connected_route_too_long");

		fm_earth_venue::Query many_component = valid;
		many_component.has_component = true;
		for (std::size_t i = 0; i <= fm_earth_venue::max_component_routes; ++i)
			many_component.component.push_back("r" + std::to_string(i));
		UASSERT(run_error(anchors, many_component) == "too_many_component_routes");

		fm_earth_venue::Query long_component = valid;
		long_component.has_component = true;
		long_component.component = {repeat("a", fm_earth_venue::max_route_id_length + 1)};
		UASSERT(run_error(anchors, long_component) == "component_route_too_long");

		UASSERT(run(anchors, valid) == (std::vector<std::size_t>{1}));
		valid.day = fm_earth_venue::max_day;
		valid.timeofday = 1.0;
		valid.weekday_origin = 6;
		valid.kind = fm_earth_venue::max_kind;
		valid.radius = fm_earth_venue::max_radius;
		UASSERT(run(anchors, valid).empty());
	}

	void testBindingAnchorShapes()
	{
		lua_State *L = luaL_newstate();
		UASSERT(L);
		const auto push_pos = [L](int x, int y, int z) {
			lua_createtable(L, 0, 3);
			lua_pushinteger(L, x);
			lua_setfield(L, -2, "x");
			lua_pushinteger(L, y);
			lua_setfield(L, -2, "y");
			lua_pushinteger(L, z);
			lua_setfield(L, -2, "z");
		};
		lua_createtable(L, 2, 0);
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "kind");
		push_pos(1, 2, 3);
		lua_setfield(L, -2, "pos");
		lua_pushliteral(L, "a");
		lua_setfield(L, -2, "route_id");
		lua_rawseti(L, -2, 1);
		lua_createtable(L, 0, 1);
		lua_createtable(L, 0, 3);
		lua_pushinteger(L, 1);
		lua_setfield(L, -2, "kind");
		push_pos(2, 2, 3);
		lua_setfield(L, -2, "pos");
		lua_pushliteral(L, "b");
		lua_setfield(L, -2, "route_id");
		lua_setfield(L, -2, "anchor");
		lua_rawseti(L, -2, 2);
		lua_pushinteger(L, 1);
		push_pos(0, 2, 3);
		lua_pushinteger(L, 10);
		lua_createtable(L, 0, 2);
		lua_pushboolean(L, 1);
		lua_setfield(L, -2, "a");
		lua_pushboolean(L, 1);
		lua_setfield(L, -2, "b");
		lua_pushboolean(L, 0);
		lua_pushinteger(L, 0);
		lua_pushnumber(L, 0.5);
		lua_pushinteger(L, 0);
		UASSERT(lua_gettop(L) == 9);
		UASSERT(ModApiFmMob::l_native_earth_mob_venue_filter(L) == 1);
		UASSERT(lua_istable(L, -1) && lua_objlen(L, -1) == 2);
		lua_rawgeti(L, -1, 1);
		lua_rawgeti(L, -2, 2);
		UASSERT(lua_tointeger(L, -2) == 1 && lua_tointeger(L, -1) == 2);
		lua_close(L);
	}

	void testDuplicateInputs()
	{
		std::vector<fm_earth_venue::Anchor> anchors = {anchor(1, 0, 0, 0)};
		fm_earth_venue::Query duplicated_component = query(1, 0, 0, 0, 0);
		duplicated_component.has_component = true;
		duplicated_component.component = {"market", "market"};
		UASSERT(run_error(anchors, duplicated_component) == "duplicate_component_route");

		fm_earth_venue::Anchor duplicated_routes = anchor(1, 0, 0, 0);
		duplicated_routes.connected_routes = {"market", "market"};
		UASSERT(run_error({duplicated_routes}, query(1, 0, 0, 0, 0)) ==
				"duplicate_connected_route");
	}
};

static TestFmEarthVenue g_test_instance;
