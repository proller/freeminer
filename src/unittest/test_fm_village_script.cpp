// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "mock_server.h"
#include "exceptions.h"

#include <fstream>
#include <iostream>
#include <string>

class TestFmVillageScript : public TestBase
{
public:
	TestFmVillageScript() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmVillageScript"; }
	void runTests(IGameDef *) override
	{
		TEST(testHouseRoadLinks);
		TEST(testBootstrapClear);
		TEST(testLighting);
		TEST(testWoodProcessing);
		TEST(testFlexibleSites);
		TEST(testIdleGather);
		TEST(testFlexibleBuild);
		TEST(testGalleryShift);
		TEST(testBootstrapPaths);
		TEST(testFlexibleIdentity);
		TEST(testFieldExpansion);
		TEST(testBootstrapFood);
		TEST(testDefaultTools);
		TEST(testRoomMaterialFamily);
		TEST(testDeadResidentJobRecovery);
		TEST(testAutoForage);
		TEST(testWheatSeedDependency);
		TEST(testPlayerDelivery);
		TEST(testStockpileRetarget);
		TEST(testStockpileReservations);
		TEST(testJobRecoveryCommittedPlant);
	}

	void testHouseRoadLinks()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(
assert(type(core.native_village_register_house_road_links_api) == "function")

local function copy(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, entry in pairs(value) do result[key] = copy(entry) end
	return result
end

ItemStack = function(value)
	local name, count = tostring(value or ""):match("^(%S+)%s*(%d*)$")
	count = tonumber(count) or (name and 1 or 0)
	return {
		get_name = function() return name or "" end,
		get_count = function() return count end,
	}
end

local is_pos
local village_store, save_calls, save_ok, set_areas_ok, set_areas_calls
local queue_build_calls, queue_build_ok, project_complete, add_project_fail
local road_link, last_entrance, last_project, stock, stock_requests
local release_reasons, nodes, protected_positions, path_ok, sector_ret
local flexible_road, entrance_calls

local function fields_view(id, fields)
	local source = village_store[id]
	if not source then return nil end
	local view = {}
	for _, name in ipairs(fields) do view[name] = copy(source[name]) end
	return view
end

core.native_village_store_fields = function(id, fields)
	return fields_view(id, fields)
end
core.native_village_store_jobs = function(id, fields)
	local source = village_store[id]
	local jobs = {}
	for _, job in ipairs(source and source.jobs or {}) do
		local view = {}
		for _, name in ipairs(fields) do view[name] = job[name] end
		if next(view) ~= nil or #fields > 0 then jobs[#jobs + 1] = view end
	end
	return jobs
end
core.native_village_store_set_village_fields = function(id, update)
	save_calls = save_calls + 1
	if not save_ok then return false end
	local source = village_store[id]
	if not source then return false end
	for key, value in pairs(update) do source[key] = copy(value) end
	return true
end
core.get_node_or_nil = function(pos)
	if type(pos) ~= "table" then return nil end
	local node = nodes[pos.x .. ":" .. pos.y .. ":" .. pos.z]
	return node and copy(node) or nil
end
core.is_protected = function(pos, actor)
	if type(pos) ~= "table" then return false end
	return protected_positions[pos.x .. ":" .. pos.y .. ":" .. pos.z ..
		":" .. tostring(actor)] == true
end
core.native_mob_has_ground_path = function()
	return path_ok
end

is_pos = function(pos)
	return type(pos) == "table" and type(pos.x) == "number" and
		type(pos.y) == "number" and type(pos.z) == "number"
end

local api = {}
freeminer_villagers = api
api._copy = copy
api._position = function(pos)
	if is_pos(pos) then return copy(pos) end
	return nil
end
api.near = function(first, second, radius)
	return is_pos(first) and is_pos(second) and
		math.abs(first.x - second.x) <= radius and
		math.abs(first.y - second.y) <= radius and
		math.abs(first.z - second.z) <= radius
end
api.MAX_RESOURCE_AREAS = 4
api.get_stockpile = function()
	return copy(stock)
end
api.house_entrance_position = function(origin, rotation)
	entrance_calls[#entrance_calls + 1] = rotation
	return {x=origin.x - 1, y=origin.y + 1, z=origin.z + 1}
end
api.sector_for_origin = function()
	if sector_ret then return sector_ret[1], copy(sector_ret[2]) end
	return nil, nil
end
api.is_safe_node_position = function(pos)
	return is_pos(pos)
end
api.set_resource_areas = function(id, areas)
	set_areas_calls = set_areas_calls + 1
	if not set_areas_ok then return false end
	if village_store[id] then village_store[id].resource_areas = copy(areas) end
	return true
end
api.queue_build = function(_, project_id)
	queue_build_calls = queue_build_calls + 1
	if not queue_build_ok then return nil, "queue denied" end
	return "build-job-" .. tostring(project_id)
end
api.create_flexible_road_template = function(link, snapshot)
	if flexible_road then return flexible_road(link, snapshot) end
	return nil, nil, nil, "insufficient road material"
end
api.add_build_project = function(village_id, template, origin, actor, rotation,
		on_create, managed_adapter, template_definition)
	local record = village_store[village_id]
	local id = tostring(record.next_project or 1)
	record.next_project = (record.next_project or 1) + 1
	record.projects[id] = {
		id = id, template = template, origin = copy(origin), actor = actor,
		rotation = rotation, complete = project_complete,
	}
	if on_create and on_create(record, id) == false then
		record.projects[id] = nil
		return nil, "project setup failed"
	end
	last_project = {
		id = id, template = template, origin = copy(origin), actor = actor,
		rotation = rotation, definition = copy(template_definition),
	}
	if add_project_fail then return nil, "road link project could not start" end
	return "road-job-" .. id
end

local helpers = {
	ROAD_ITEM = "default:gravel",
	STAIR_ITEM = "stairs:stair_cobble",
	same_area = function(first, second)
		if type(first) ~= "table" or type(second) ~= "table" then return false end
		return first.id == second.id and is_pos(first.min) and is_pos(second.min) and
			is_pos(first.max) and is_pos(second.max) and
			first.min.x == second.min.x and first.min.y == second.min.y and
			first.min.z == second.min.z and first.max.x == second.max.x and
			first.max.y == second.max.y and first.max.z == second.max.z
	end,
	request_road_stock = function(village, item, needed)
		stock_requests[#stock_requests + 1] = {village = village, item = item, needed = needed}
		return true
	end,
	release_pending_house_plot = function(village, reason)
		release_reasons[#release_reasons + 1] = reason
		local id = village and village.id or "v"
		if village_store[id] then village_store[id].pending_house_plot = nil end
		return nil, reason
	end,
	find_road_link = function(_, entrance, actor)
		last_entrance = copy(entrance)
		if not road_link then return nil, "no road link" end
		return copy(road_link)
	end,
}

local initial_origin = {x=6, y=1, z=0}
local road_cells = {{x=7, y=2, z=1}, {x=8, y=2, z=1}}

local function base_road_link()
	return {
		template = "road_1",
		origin = {x=7, y=1, z=0},
		rotation = 270,
		cells = copy(road_cells),
		entrance = {x=6, y=2, z=1},
		source_road = {x=5, y=2, z=0},
		area = {
			id = "road-link", kind = "road", actor = "alice",
			min = {x=7, y=1, z=0}, max = {x=8, y=1, z=0},
		},
		template_definition = {steps = {
			{node = {name="default:gravel", param2=0}},
			{node = {name="default:gravel", param2=0}},
		}},
	}
end

local function reset()
	village_store = {v = {
		id = "v",
		setup_actor = "alice",
		boundary = {min={x=-10, y=0, z=-10}, max={x=10, y=10, z=10}},
		entrance = {x=0, y=1, z=0},
		meeting = {x=0, y=0, z=0},
		stockpile = {x=5, y=0, z=5},
		next_project = 1,
		projects = {},
		jobs = {},
		resource_areas = {},
		sectors = {},
		stock_targets = {},
		service_paths = {},
		sector_approach_bounds = {},
	}}
	save_calls = 0
	save_ok = true
	set_areas_ok = true
	set_areas_calls = 0
	queue_build_calls = 0
	queue_build_ok = true
	project_complete = false
	add_project_fail = false
	road_link = base_road_link()
	last_entrance = nil
	last_project = nil
	stock = {"default:gravel 10"}
	stock_requests = {}
	release_reasons = {}
	nodes = {}
	protected_positions = {}
	path_ok = true
	sector_ret = nil
	flexible_road = nil
	entrance_calls = {}
end

core.native_village_register_house_road_links_api(api, helpers)

-- Route discovery uses the house entrance position and validates the origin.
reset()
local found = assert(api.find_house_road_link(village_store.v, initial_origin, "alice", 90))
assert(found.template == "road_1" and found.rotation == 270)
assert(last_entrance.x == 5 and last_entrance.y == 2 and last_entrance.z == 1)
assert(entrance_calls[#entrance_calls] == 90)
road_link = nil
local missing, missing_error = api.find_house_road_link(village_store.v, initial_origin,
	"alice", 90)
assert(missing == nil and missing_error == "no road link")
road_link = base_road_link()
local invalid, invalid_error = api.find_house_road_link(village_store.v, {x=0}, "alice", 90)
assert(invalid == nil and invalid_error == "invalid house link")

-- Fallback entrance is used when the game has no house_entrance_position callback.
reset()
api.house_entrance_position = nil
local fallback_link = api.find_house_road_link(village_store.v, initial_origin, "alice", 0)
assert(fallback_link)
assert(last_entrance.x == initial_origin.x - 1 and
	last_entrance.y == initial_origin.y + 1 and last_entrance.z == initial_origin.z + 1)
api.house_entrance_position = function(origin, rotation)
	entrance_calls[#entrance_calls + 1] = rotation
	return {x=origin.x - 1, y=origin.y + 1, z=origin.z + 1}
end

-- A normal gravel road reserves the pending house plot through add_build_project.
reset()
local job = api.start_house_road_link("v", "house", initial_origin, "alice", nil, 90)
assert(job == "road-job-1")
local pending = village_store.v.pending_house_plot
assert(pending and pending.template == "house" and pending.actor == "alice" and
	pending.rotation == 90 and pending.project_id == "1")
assert(pending.origin.x == initial_origin.x and pending.origin.y == initial_origin.y and
	pending.origin.z == initial_origin.z)
assert(pending.road_item == "default:gravel" and pending.road_param2 == 0)
assert(pending.road_surfaces == nil and #pending.cells == 2)
assert(pending.area and pending.area.id == "road-link")
assert(last_project and last_project.template == "road_1" and last_project.rotation == 270)
assert(last_project.definition and #last_project.definition.steps == 2)

-- An existing pending plot is only replaced by the authorized clearance retry.
local repeat_job, repeat_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", nil, 90)
assert(repeat_job == nil and repeat_error == "house road link already pending")
village_store.v.pending_house_plot = {
	template = "house", origin = copy(initial_origin), actor = "alice", rotation = 90,
	clearance_ready = true, for_existing_residents = true,
}
assert(api.start_house_road_link("v", "house", initial_origin, "alice", nil, 90) ==
	"road-job-2")
assert(village_store.v.pending_house_plot.for_existing_residents == true)
assert(village_store.v.pending_house_plot.project_id == "2")
-- A different rotation is a different plot and may not replace the reservation.
village_store.v.pending_house_plot.clearance_ready = true
local rotated_job, rotated_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", nil, 180)
assert(rotated_job == nil and rotated_error == "house road link already pending")

-- Only the setup actor may expand housing.
reset()
local actor_job, actor_error = api.start_house_road_link("v", "house", initial_origin,
	"bob", nil, 90)
assert(actor_job == nil and actor_error ==
	"only the village setup actor can expand housing")

-- Insufficient gravel requests both road and cobble stock without starting a project.
reset()
stock = {"default:gravel 0"}
local no_stock, no_stock_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", nil, 90)
assert(no_stock == nil and no_stock_error ==
	"insufficient gravel or matching stairs for road link")
assert(#stock_requests == 2 and stock_requests[1].item == "default:gravel" and
	stock_requests[1].needed == 2 and stock_requests[2].item == "default:cobble" and
	stock_requests[2].needed == 2)
assert(village_store.v.next_project == 1 and village_store.v.pending_house_plot == nil)

-- Matching stairs are preferred over gravel when enough are available.
reset()
road_link.stair_template = "stairs_template"
road_link.stair_param2 = 2
stock = {"stairs:stair_cobble 2"}
assert(api.start_house_road_link("v", "house", initial_origin, "alice", nil, 90) ==
	"road-job-1")
pending = village_store.v.pending_house_plot
assert(pending.road_item == "stairs:stair_cobble" and pending.road_param2 == 2)
assert(last_project.template == "stairs_template" and last_project.rotation == 0)

-- Flexible road surfaces are derived from the resolved template definition.
reset()
stock = {"default:gravel 0"}
flexible_road = function()
	return "road_flexible_test", {steps = {
		{node = {name="default:gravel", param2=1}},
		{node = {name="default:cobble", param2=2}},
	}}, "default:cobble", nil
end
assert(api.start_house_road_link("v", "house", initial_origin, "alice", nil, 90) ==
	"road-job-1")
pending = village_store.v.pending_house_plot
assert(pending.road_item == "default:cobble" and pending.road_param2 == 0)
assert(pending.road_surfaces and pending.road_surfaces["7:2:1"].name == "default:gravel" and
	pending.road_surfaces["7:2:1"].param2 == 1)
assert(pending.road_surfaces["8:2:1"].name == "default:cobble" and
	pending.road_surfaces["8:2:1"].param2 == 2)

-- A non-insufficient flexible template failure is reported directly.
reset()
stock = {"default:gravel 0"}
flexible_road = function() return nil, nil, nil, "template registry unavailable" end
local flex_fail, flex_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", nil, 90)
assert(flex_fail == nil and flex_error == "template registry unavailable")

-- The resource area limit blocks new road reservations.
reset()
for index = 1, api.MAX_RESOURCE_AREAS do
	village_store.v.resource_areas[index] = {
		id = "area-" .. index, kind = "road", actor = "alice",
		min = {x=0, y=0, z=0}, max = {x=0, y=0, z=0},
	}
end
local limit_job, limit_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", nil, 90)
assert(limit_job == nil and limit_error == "resource area limit reached")

-- Sector authorization must match the origin's sector.
reset()
sector_ret = {"sector-1", {id="sector-1"}}
assert(api.start_house_road_link("v", "house", initial_origin, "alice", "sector-1", 90) ==
	"road-job-1")
assert(village_store.v.pending_house_plot.sector_id == "sector-1")
reset()
sector_ret = {"sector-2", {id="sector-2"}}
local sector_job, sector_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", "sector-1", 90)
assert(sector_job == nil and sector_error ==
	"house origin does not match the authorized sector")

-- A project failure is surfaced.
reset()
add_project_fail = true
local failed_job, failed_error = api.start_house_road_link("v", "house", initial_origin,
	"alice", nil, 90)
assert(failed_job == nil and failed_error == "road link project could not start")

-- ---- advance_house_road_link ----
local function start_pending_for_advance(with_sector)
	reset()
	if with_sector then sector_ret = {"sector-1", {id="sector-1"}} end
	assert(api.start_house_road_link("v", "house", initial_origin, "alice",
		with_sector and "sector-1" or nil, 90) == "road-job-1")
	if with_sector then
		village_store.v.sectors = {["sector-1"] = {id="sector-1"}}
	end
	nodes["7:2:1"] = {name="default:gravel", param2=0}
	nodes["8:2:1"] = {name="default:gravel", param2=0}
end

-- No pending plot and missing project states.
reset()
local no_pending, no_pending_error = api.advance_house_road_link("v")
assert(no_pending == nil and no_pending_error == "no pending house road link")
start_pending_for_advance(false)
village_store.v.projects["1"] = nil
local no_project, no_project_error = api.advance_house_road_link("v")
assert(no_project == nil and no_project_error == "house access road project is missing")

-- An incomplete road resumes its build job without claiming completion.
start_pending_for_advance(false)
local advancing, advancing_error = api.advance_house_road_link("v")
assert(advancing == nil and advancing_error ==
	"house access road is under construction")
assert(queue_build_calls == 1)
village_store.v.jobs = {{kind="build", project="1"}}
advancing, advancing_error = api.advance_house_road_link("v")
assert(advancing == nil and advancing_error ==
	"house access road is under construction")
assert(queue_build_calls == 1)

-- A completed road commits readiness for the plot and its sector.
start_pending_for_advance(true)
project_complete = true
village_store.v.projects["1"].complete = true
assert(api.advance_house_road_link("v") == true)
pending = village_store.v.pending_house_plot
local sector = village_store.v.sectors["sector-1"]
assert(pending.road_ready == true and save_calls == 1)
assert(sector.road_ready == true and sector.road_project_id == "1")
assert(#sector.road_cells == #road_cells and sector.road_cells[1].x == 7)
assert(sector.road_entrance.x == pending.entrance.x and sector.actor == "alice")
assert(sector.road_surfaces == nil)
-- Re-running after readiness is a no-op.
assert(api.advance_house_road_link("v") == true and save_calls == 1)

-- A changed road cell releases the plot reservation.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
nodes["7:2:1"] = {name="default:dirt", param2=0}
local changed, changed_error = api.advance_house_road_link("v")
assert(changed == nil and changed_error ==
	"completed road link changed; plot reservation released")
assert(#release_reasons == 1 and village_store.v.pending_house_plot == nil)

-- A protected road cell also releases the plot reservation.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
protected_positions["7:2:1:"] = true
changed, changed_error = api.advance_house_road_link("v")
assert(changed == nil and changed_error ==
	"completed road link changed; plot reservation released")

-- An unreachable completed road releases the plot reservation.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
path_ok = false
local unreachable, unreachable_error = api.advance_house_road_link("v")
assert(unreachable == nil and unreachable_error ==
	"completed road link is not reachable; plot reservation released")

-- A missing maintenance area is registered from the pending road.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
assert(api.advance_house_road_link("v") == true)
assert(set_areas_calls == 1 and #village_store.v.resource_areas == 1 and
	village_store.v.resource_areas[1].id == "road-link")

-- An outdated maintenance area with different bounds is replaced from the road.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
village_store.v.resource_areas = {{
	id = "road-link", kind = "road", actor = "alice",
	min = {x=0, y=0, z=0}, max = {x=0, y=0, z=0},
}}
set_areas_calls = 0
assert(api.advance_house_road_link("v") == true)
assert(set_areas_calls == 1 and #village_store.v.resource_areas == 1)
local replaced = village_store.v.resource_areas[1]
assert(replaced.id == "road-link" and replaced.min.x == 7 and replaced.max.x == 8)

-- A pending road whose sector disappeared cannot commit readiness.
start_pending_for_advance(true)
project_complete = true
village_store.v.projects["1"].complete = true
village_store.v.sectors = {}
local sector_lost, sector_lost_error = api.advance_house_road_link("v")
assert(sector_lost == nil and sector_lost_error == "authorized housing sector disappeared")

-- Failing to register the maintenance area reports an error.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
set_areas_ok = false
local area_fail, area_error = api.advance_house_road_link("v")
assert(area_fail == nil and area_error ==
	"completed road could not be registered for maintenance")

-- Failing to save readiness reports an error.
start_pending_for_advance(false)
project_complete = true
village_store.v.projects["1"].complete = true
save_ok = false
local save_fail, save_error = api.advance_house_road_link("v")
assert(save_fail == nil and save_error ==
	"completed road readiness could not be saved")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}

	void testBootstrapClear()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(
local village = {id="v",stockpile_start=true,setup_actor="village",resource_areas={},
	jobs={},projects={},residents={}}
local origin = {x=10,y=1,z=10}
local bounds = {min_x=0,max_x=1,min_y=0,max_y=1,min_z=0,max_z=1}
local changed, protected, created, now = {}, false, 0, 100
local function key(p) return p.x..":"..p.y..":"..p.z end
local function copy(t)
	if type(t)~="table" then return t end
	local out={} for k,v in pairs(t) do out[k]=copy(v) end return out
end
ItemStack = function(value)
	local name, count = tostring(value or ""):match("^(%S+)%s*(%d*)$")
	count = tonumber(count) or (name and 1 or 0)
	return {get_name=function() return name or "" end,
		get_count=function() return count end}
end
core.registered_nodes={air={walkable=false}, dirt={walkable=true},
	["default:grass_1"]={buildable_to=true,groups={flora=1}},
	["default:jungletree"]={walkable=true,groups={tree=1}},
	["default:jungleleaves"]={walkable=true,groups={leaves=1}},
	["default:stone"]={walkable=true,groups={cracky=1}},
	["default:water_flowing"]={walkable=false,liquidtype="flowing"},
	["test:chest"]={walkable=true}}
core.get_node_or_nil=function(p)
	return copy(changed[key(p)] or {name=p.y==0 and "dirt" or "air"})
end
core.get_node_drops=function(name)
	return name == "default:stone" and {"default:cobble"} or {name}
end
core.serialize=function() return "{}" end
core.get_us_time=function() return now*1000000 end
core.is_protected=function() return protected end
core.native_village_store_fields = nil
core.native_village_store_set_village_fields = function(_, fields)
	for field, value in pairs(fields) do village[field] = value end
	return true
end
core.native_village_store_job_fields = function(_, job_id, fields)
	for _, job in ipairs(village.jobs) do
		if job.id == job_id then
			local out = {id=job_id}
			for _, field in ipairs(fields) do out[field] = job[field] end
			return out
		end
	end
end
core.native_village_store_set_job_fields = function(_, job_id, fields)
	for _, job in ipairs(village.jobs) do
		if job.id == job_id then
			for field, value in pairs(fields) do job[field] = value end
			return true
		end
	end
	return false
end
core.native_village_store_append_job = function(_, job)
	job.id = #village.jobs + 1
	village.jobs[#village.jobs + 1] = job
	return job.id
end

local api = {
	_copy=copy, _load=function() return village end, _save=function() return true end,
	is_safe_node_position=function() return true end, inside_village=function() return true end,
	is_stable_build_support=function(node) return node.name=="dirt" end,
	set_resource_areas=function(_, areas) village.resource_areas=areas; return true end,
	area_for=function(_, id)
		for _,area in ipairs(village.resource_areas) do
			if area.id==id then return area end
		end
	end,
	find_standing=function(p) return {x=p.x+1,y=p.y,z=p.z} end,
	near=function(a,b) return a.x==b.x and a.y==b.y and a.z==b.z end,
	inspect_resource_site=function(_, _, work)
		return {name=core.get_node_or_nil(work).name, param2=0, actor="village"}
	end,
	append_job=function(record, job) job.id=1; record.jobs[#record.jobs+1]=job; return 1 end,
	append_job_saved=function(record, job) job.id=1; record.jobs[#record.jobs+1]=job; return true end,
	add_build_project=function(_, template, p, actor)
		assert(template=="house" and p.x==10)
		created=created+1
		local project={id="project_"..created,template=template,actor=actor,origin=copy(p)}
		village.projects[#village.projects+1]=project
		return project
	end,
}
core.native_village_register_bootstrap_clear_api(api)

local flora = {x=10,y=1,z=10}
changed[key(flora)] = {name="default:grass_1"}
protected = true
assert(not api.start_bootstrap_clearance("v", origin, "house", bounds))
protected = false
changed[key(flora)] = {name="default:water_flowing"}
assert(api.start_bootstrap_clearance("v", origin, "house", bounds))
assert(village.bootstrap_clearance and #village.resource_areas==1)
village.resource_areas={}; village.bootstrap_clearance=nil
changed[key(flora)] = {name="default:grass_1"}
changed[key({x=11,y=1,z=11})] = {name="test:chest"}
assert(not api.start_bootstrap_clearance("v", origin, "house", bounds))
changed[key({x=11,y=1,z=11})] = nil
assert(api.start_bootstrap_clearance("v", origin, "house", bounds))
changed[key(flora)] = {name="default:stone"}
assert(api.advance_bootstrap_clearance("v"))
assert(village.jobs[1].drop_name=="default:cobble",
	"stone clearance jobs must expect the normal stone-to-cobble drop")
village.jobs[1].drop_name="default:stone"
assert(api.advance_bootstrap_clearance("v") and
	village.jobs[1].drop_name=="default:cobble",
	"saved legacy stone clearance jobs must be repaired in place")
village.jobs={}
changed[key(flora)] = {name="default:grass_1"}
assert(api.advance_bootstrap_clearance("v"))
assert(village.jobs[1].managed_adapter=="bootstrap_flora" and village.jobs[1].role=="builder")
local old_target=copy(village.jobs[1].target)
core.native_mob_has_ground_path=function() return true end
api.has_job_lease=function() return true end
api.line_to_node_clear=function() return true end
api.retarget_work=function() return true end
local old_find=api.find_reachable_standing
api.find_reachable_standing=function(origin,p,_,_,accept_feet,accept_candidate,jump,drop)
	assert(origin.x==old_target.x and jump==1 and drop==1)
	local alternative={x=p.x-1,y=p.y,z=p.z}
	assert(accept_feet(alternative,{name="air"}) and accept_candidate(alternative))
	assert(core.native_mob_has_ground_path(origin,alternative,jump,drop))
	return alternative
end
assert(api.refresh_bootstrap_standing({job=village.jobs[1],village="v",resident="a",token=1},
	{get_pos=function() return old_target end}))
assert(village.jobs[1].target.x==flora.x-1)
api.find_reachable_standing=old_find
assert(api.advance_bootstrap_clearance("v") and #village.resource_areas==1)
changed[key(flora)] = {name="air"}
village.jobs = {}
assert(api.advance_bootstrap_clearance("v"))
assert(not village.bootstrap_clearance and #village.resource_areas==0 and
	village.pending_house_plot and created==0,
	"cleared plot should persist a handoff for the normal house planner")
changed[key(flora)] = {name="default:jungletree"}
changed[key({x=11,y=2,z=11})] = {name="default:jungleleaves"}
village.pending_house_plot=nil
assert(api.start_bootstrap_clearance("v", origin, "house", bounds))
local adv_ok, adv_err = api.advance_bootstrap_clearance("v")
local job_one = village.jobs[1]
assert(adv_ok and job_one and job_one.expected and
	job_one.expected.name=="default:jungletree",
	"advance="..tostring(adv_ok).." err="..tostring(adv_err)..
	" jobs="..tostring(#village.jobs).." expected="..
	tostring(job_one and job_one.expected and job_one.expected.name)..
	" plan="..tostring(village.bootstrap_clearance ~= nil))
village.jobs={}; village.resource_areas={}; village.bootstrap_clearance=nil
changed[key({x=11,y=2,z=11})]=nil
changed[key(flora)] = {name="default:grass_1"}
village.resource_areas={{id="bootstrap_clearance",kind="bootstrap_clearance",actor="village"}}
village.jobs={{id=2,area_id="bootstrap_clearance"}}
assert(not api.start_bootstrap_clearance("v", origin, "house", bounds))
village.jobs={}
assert(api.start_bootstrap_clearance("v", origin, "house", bounds))
village.resource_areas={}
assert(api.advance_bootstrap_clearance("v") and not village.bootstrap_clearance)
village.pending_house_plot=nil
changed[key(flora)] = {name="default:grass_1"}
assert(api.start_bootstrap_clearance("v", origin, "bootstrap_cistern", bounds))
assert(api.advance_bootstrap_clearance("v") and #village.jobs==1)
changed[key(flora)] = {name="air"}
village.jobs={}
assert(api.advance_bootstrap_clearance("v"))
assert(not village.bootstrap_clearance and not village.pending_house_plot and
	#village.resource_areas==0, "cistern clearance must not reserve a house plot")
changed[key(flora)] = {name="default:grass_1"}
assert(api.start_bootstrap_clearance("v", origin, "house", bounds))
changed[key(flora)] = {name="default:water_flowing"}
assert(api.advance_bootstrap_clearance("v") and village.bootstrap_clearance.water_blocked_since==100)
now=161
village.jobs={{id=3,kind="clear_water"}}
assert(api.advance_bootstrap_clearance("v") and village.bootstrap_clearance)
village.jobs={}
ItemStack=function(name) return {get_name=function() return name end} end
village.residents.a={carried="freeminer_villagers:absorbent_pad"}
assert(api.advance_bootstrap_clearance("v") and village.bootstrap_clearance)
village.residents.a=nil
assert(api.advance_bootstrap_clearance("v") and not village.bootstrap_clearance and
	#village.resource_areas==0 and village.initial_house_cursor==2)
changed[key(flora)] = {name="default:grass_1"}
assert(not api.start_bootstrap_clearance("v", origin, "house", bounds))
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testLighting()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(
local village
local function position(pos)
	return {x=pos.x,y=pos.y,z=pos.z}
end
local admit = true
local next_job = 0
local light_samples = {}
local target = 8
local protected = false
local globalsteps = {}

core.get_item_group = function() return 0 end
core.settings = {get = function(_, key) return target end}
core.registered_nodes = {
	air={walkable=false,buildable_to=true},
	["default:stone"]={walkable=true},
	["default:torch"]={walkable=false},
}
core.register_native_periodic_step = function(_, callback)
	globalsteps[#globalsteps+1] = callback
	return true
end
core.get_node_or_nil = function(pos)
	local floor = pos.x >= 8 and pos.x <= 12 and pos.z >= 8 and pos.z <= 12 and 1 or 0
	return {name=pos.y <= floor and "default:stone" or "air", param2=0}
end
core.get_node_light = function(pos, timeofday)
	light_samples[#light_samples+1] = {pos=position(pos), timeofday=timeofday}
	return 1
end
core.is_protected = function() return protected end
core.get_connected_players = function() return {} end
core.get_mod_storage = function()
	return {to_table=function() return {fields={["village:lit"]="saved"}} end}
end
core.native_village_store_fields = nil

local api = {
	_register_village_created_callback=function() end,
	register_build_template=function() return true end,
	_load=function() return village end,
	_save=function(value) village=value end,
	get=function() return village end,
	is_safe_node_position=function(pos)
		return type(pos)=="table" and pos.x~=nil and pos.y~=nil and pos.z~=nil
	end,
	is_safe_road_surface=function(node)
		return node and node.name=="default:stone"
	end,
	inspect_bed=function(_, bed) return bed.usable and position(bed.pos) or nil end,
	add_build_project=function(_, template, origin, actor, rotation, _, managed_adapter)
		if not admit then return nil, "admission disabled" end
		assert(template=="road_light" and actor=="village" and rotation==0)
		next_job=next_job+1
		assert(village.next_project)
		local id=tostring(village.next_project)
		village.next_project=village.next_project+1
		village.projects[id]={id=id,template=template,origin=position(origin),
			actor=actor,rotation=rotation,next_step=1}
		village.jobs[#village.jobs+1]={id=next_job,kind="build",project=id,
			target=position(origin),managed_adapter=managed_adapter}
		return next_job
	end,
	_position=function(pos) return position(pos) end,
	near=function(first, second, radius)
		return math.abs(first.x-second.x)<=radius and math.abs(first.y-second.y)<=radius and
			math.abs(first.z-second.z)<=radius
	end,
	inside_village=function() return true end,
	in_approved_area=function(v, pos, area_id)
		for _, area in ipairs(v.resource_areas or {}) do
			if area.id == area_id then
				return pos.x >= area.min.x and pos.x <= area.max.x and
					pos.y >= area.min.y and pos.y <= area.max.y and
					pos.z >= area.min.z and pos.z <= area.max.z
			end
		end
		return false
	end,
	area_for=function(v, area_id)
		for _, area in ipairs(v.resource_areas or {}) do
			if area.id == area_id then return area end
		end
	end,
	is_stable_build_support=function(node)
		return node and node.name == "default:stone"
	end,
}
freeminer_villagers = api

local function reset(areas)
	village={id="lit",meeting={x=0,y=1,z=0},setup_actor="village",
		resource_areas=areas or {},projects={},jobs={},beds={},next_project=1}
	next_job=0
	light_samples={}
	admit=true
	protected=false
end

core.native_village_register_lighting_api(api)

reset({{id="road",kind="road",actor="village",
	min={x=0,y=1,z=0},max={x=0,y=1,z=0}}})
assert(globalsteps[1])
local first=assert(api.plan_default_village_lighting("lit"))
assert(first==1 and #light_samples==1)
assert(light_samples[1].timeofday==0,"road lighting must sample night, not daylight")
assert(light_samples[1].pos.x==0 and light_samples[1].pos.y==1 and light_samples[1].pos.z==0)
assert(village.jobs[1].managed_adapter=="lighting")
assert(village.projects["1"].origin.x==1 and village.projects["1"].origin.y==1)
assert(not api.plan_default_village_lighting("lit"))
assert(next_job==1,"a pending light must not be queued twice")

local area={id="large",kind="road",actor="village",
	min={x=0,y=1,z=0},max={x=7,y=1,z=7}}
reset({area})
admit=false
assert(not api.plan_default_village_lighting("lit"))
assert(#light_samples==32)
assert(light_samples[1].timeofday==0)
assert(next_job==0)
assert(not api.plan_default_village_lighting("lit"))
assert(#light_samples==64)

area={id="large",kind="road",actor="village",min={x=0,y=1,z=0},max={x=0,y=1,z=0}}
village.resource_areas={area}
light_samples={}
api.plan_default_village_lighting("lit")
assert(#light_samples==1 and light_samples[1].pos.y==1)

reset()
village.beds={home={pos={x=10,y=2,z=10},resident="resident",usable=true}}
local indoor=assert(api.plan_default_village_lighting("lit"))
assert(indoor==1 and #light_samples==1)
assert(light_samples[1].pos.x==10 and light_samples[1].pos.y==3 and
	light_samples[1].pos.z==10 and light_samples[1].timeofday==0)
assert(village.projects["1"].origin.x==11 and village.projects["1"].origin.y==2 and
	village.projects["1"].origin.z==10)

reset({{id="protected_road",kind="road",actor="village",
	min={x=0,y=1,z=0},max={x=0,y=1,z=0}}})
protected=true
assert(not api.plan_default_village_lighting("lit"))
assert(next_job==0 and #village.jobs==0)

protected=false
village.alarm={last_seen=1}
light_samples={}
assert(not api.plan_default_village_lighting("lit"))
assert(#light_samples==0)
village.alarm=nil
target=0
assert(not api.plan_default_village_lighting("lit"))
assert(#light_samples==0)
target=8
assert(api.plan_default_village_lighting("lit"))
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testWoodProcessing()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(local function copy(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, child in pairs(value) do result[copy(key)] = copy(child) end
	return result
end

local now = 1000000
local core_stubs = {get_us_time=function() return now end,log=function() end,
	pos_to_string=function(pos) return ("(%s,%s,%s)"):format(pos.x,pos.y,pos.z) end,
	native_mob_lumber_demand_context=function(village,shortages,bills,trunks,trees,unmet)
		local needed={}
		for _,entry in ipairs(shortages or {}) do
			if (entry.pending_transfers or 0)==0 and trunks[entry.name] and unmet(entry)>0 then
				needed[entry.name]=true
			end
		end
		local plank=village.building_wood or "default:wood"
		local tree=trees[plank]
		local lumber_needed=tree and needed[tree] or false
		for _,bill in ipairs(bills or {}) do
			if (bill[plank] or 0)>0 then lumber_needed=true end
		end
		for _,entry in ipairs(shortages or {}) do
			if entry.name==plank and (entry.pending_transfers or 0)==0 and unmet(entry)>0 then
				lumber_needed=true
			end
		end
		local survey_needed={}
		for name,value in pairs(needed) do survey_needed[name]=value end
		if lumber_needed and tree then survey_needed[tree]=true end
		local has_wood_area=false
		for _,area in ipairs(village.resource_areas or {}) do
			if area.kind=="wood" then has_wood_area=true end
		end
		return {needed=needed,has_wood_area=has_wood_area,plank=plank,tree=tree,
			lumber_needed=lumber_needed,survey_needed=survey_needed}
	end,
	native_mob_lumber_auto_candidate=function(api,village,tree)
		return api.find_auto_woodlot(village.meeting,village.setup_actor or "",tree,true,
			function() return true end)
	end,
	native_mob_lumber_accept_candidate=function(api,copy,village,id,tree,candidate)
		local areas=copy(village.resource_areas or {})
		for _,area in ipairs(areas) do
			if area.kind=="wood" and area.min.x==candidate.min.x and
					area.max.x==candidate.max.x and area.min.z==candidate.min.z and
					area.max.z==candidate.max.z and candidate.min.y>=area.min.y and
					candidate.min.y<=area.max.y then
				area.min.y=math.min(area.min.y,candidate.min.y)
				area.max.y=math.max(area.max.y,candidate.max.y)
				return api.set_resource_areas(id,areas)
			end
		end
		for _,area in ipairs(village.resource_areas or {}) do
			if candidate.min.x<=area.max.x and candidate.max.x>=area.min.x and
					candidate.min.y<=area.max.y and candidate.max.y>=area.min.y and
					candidate.min.z<=area.max.z and candidate.max.z>=area.min.z then
				return false
			end
		end
		local area_id="auto_woodlot"
		local registered=copy(candidate)
		registered.id=area_id
		local planting_pos=registered.plant_pos
		registered.plant_pos=nil
		areas[#areas+1]=registered
		if not api.set_resource_areas(id,areas) then return false end
		local targets=copy(village.stock_targets or {})
		targets[tree]={base=4,per_resident=0}
		if api.find_unreserved_stockpile_slot(id,village.setup_actor,candidate.sapling) then
			targets[candidate.sapling]={base=2,per_resident=0}
		end
		if not api.set_stock_targets(id,targets) then
			api.set_resource_areas(id,village.resource_areas or {})
			return false
		end
		if planting_pos then
			local resident_id
			for key,resident in pairs(village.residents or {}) do
				if resident.role=="lumberjack" and (not resident_id or key<resident_id) then
					resident_id=key
				end
			end
			local planted=api.queue_seed_task(id,village.setup_actor,planting_pos,
				candidate.sapling,area_id,resident_id)
			if not planted then
				api.set_resource_areas(id,village.resource_areas or {})
				api.set_stock_targets(id,village.stock_targets or {})
				return false
			end
		end
		return true,area_id
	end,
	native_mob_lumber_area_survey=function(api,id,area,needed,state,timers,now)
		local names={}
		for name in pairs(needed) do names[#names+1]=name end
		table.sort(names)
		local survey,err=api.survey_resource_area(id,area.id,names,state.cursor,32)
		if survey then state.cursor=survey.next_cursor or 0 end
		return {survey=survey,error=err,complete=survey~=nil and not survey.next_cursor,
			empty=survey==nil or #survey.matches==0}
	end}
for k,v in pairs(core_stubs) do core[k]=v end
core.native_village_store_fields = nil
local village = {
	id="village", setup_actor="actor", building_wood="default:wood",
	meeting={x=0,y=100,z=0}, stockpile={x=0,y=100,z=0},
	residents={resident_2={role="lumberjack"}},
	jobs={}, resource_areas={{id="woodlot",kind="wood",actor="actor",
		min={x=-8,y=100,z=-8},max={x=-8,y=102,z=-8}}},
}
local candidate = {id="woodlot",kind="wood",actor="actor",item="default:tree",
	sapling="default:sapling",min={x=-8,y=100,z=-8},max={x=-8,y=103,z=-8}}
local api = {
	_load=function() return village end,
	get_stock_shortages=function()
		return {{name="default:tree",pending_transfers=0,unmet=1}}
	end,
	get_build_bill=function() return {} end,
	inside_village=function() return true end,
	find_auto_woodlot=function() return copy(candidate) end,
	survey_resource_area=function() return {matches={}} end,
	set_resource_areas=function(_, areas) village.resource_areas=copy(areas); return true end,
	find_unreserved_stockpile_slot=function() return 1 end,
	area_for=function() return nil end,
	set_stock_targets=function(_, targets) village.stock_targets=copy(targets); return true end,
	queue_seed_task=function(_, _, pos, sapling, area_id, resident_id)
		village.seed_job={pos=copy(pos),sapling=sapling,area_id=area_id,
			resident=resident_id}
		return 42
	end,
}
local area_cursor=function() return {cursor=0} end
core.native_village_register_default_wood_processing_api(
	api,copy,{["default:tree"]="default:sapling"},
	{["default:wood"]="default:tree"},{},{},area_cursor,
	function(entry) return entry.unmet end)
assert(api.plan_lumber("village"),"empty harvested woodlot should accept its replanted sapling")
assert(village.resource_areas[1].max.y == 103,
	"existing woodlot bounds should grow to include the replanted trunk")

village.resource_areas = {}
candidate.plant_pos = {x=4,y=100,z=2}
now = 12000000
assert(api.plan_lumber("village"),
	"empty village without a tree should establish a sapling woodlot")
assert(village.seed_job and village.seed_job.sapling=="default:sapling" and
	village.seed_job.pos.x==4 and village.seed_job.resident=="resident_2" and
	village.resource_areas[1].kind=="wood" and
	village.stock_targets["default:tree"].base==4,
	"starter forestry should register the woodlot, plant its stocked sapling, and target timber")
print("replanted woodlot expansion checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testFlexibleSites()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Advisory native terrain output must pass real Lua commit-side safety checks.
local world, protected = {}, {}
local function key(pos) return pos.x..":"..pos.y..":"..pos.z end
local function copy(value)
	if type(value)~="table" then return value end
	local result={} for k,v in pairs(value) do result[k]=copy(v) end return result
end
local core_stubs = {
	native_village_inspect_grade_change=function() return true end,
	get_node_or_nil=function(pos) return world[key(pos)] end,
	registered_nodes={
		["default:dirt"]={walkable=true},air={walkable=false},
		["default:water_source"]={liquidtype="source",walkable=false},
	},
	get_item_group=function() return 0 end,
	is_protected=function(_,actor) return protected[actor] == true end,
}
for k,v in pairs(core_stubs) do core[k]=v end
freeminer_villagers = {
	_copy=copy,
	_position=function(pos)
		return type(pos)=="table" and type(pos.x)=="number" and
			type(pos.y)=="number" and type(pos.z)=="number" and pos or nil
	end,
	is_safe_node_position=function(pos) return pos ~= nil end,
	inside_village=function() return true end,
	find_standing=function(pos) return copy(pos) end,
	get_template_cells=function(_, rotation)
		return {
			["0:0:0"]={pos={x=0,y=0,z=0}},
			["1:0:0"]={pos=rotation==90 and {x=0,y=0,z=1} or {x=1,y=0,z=0}},
		}
	end,
}
core.native_village_register_flexible_sites_api(freeminer_villagers)
local origin={x=10,y=2,z=10}
for x=8,13 do for z=8,13 do
	for y=-2,3 do world[key({x=x,y=y,z=z})]={name="air",param2=0} end
	world[key({x=x,y=-2,z=z})]={name="default:dirt",param2=0}
end end
world[key({x=10,y=1,z=10})]={name="default:dirt",param2=0}
world[key({x=10,y=2,z=10})]={name="default:dirt",param2=0}
-- One raised cut and a two-cell lower fill share the proposed grade y=1.
world[key({x=11,y=-1,z=10})]={name="default:dirt",param2=0}
local proposal = {
	origin=origin,grade=1,cuts={{pos={x=10,y=2,z=10},expected={name="default:dirt",param2=0}}},
	fills={{x=11,y=0,z=10},{x=11,y=1,z=10}},retained_supports={},
}
local surveyed_floor
core.native_village_plan_pads=function(_, floor) surveyed_floor=copy(floor);return {proposal} end
local plans = freeminer_villagers.plan_native_pads({}, "house", {origin}, "alice")
assert(plans and #plans==1)
assert(plans[1].cuts[1].standing.x==10 and #plans[1].fills==2)
protected.alice=true
assert(#freeminer_villagers.plan_native_pads({}, "house", {origin}, "alice")==0)
protected.alice=nil
local fluid_key=key({x=11,y=1,z=10})
world[fluid_key]={name="default:water_source",param2=0}
assert(#freeminer_villagers.plan_native_pads({}, "house", {origin}, "alice")==0)
world[fluid_key]={name="air",param2=0}
protected[""]=true
assert(#freeminer_villagers.plan_native_pads({}, "house", {origin}, "alice")==0)
protected[""]=nil
-- Native consumers never add a step when the proposal's expected node is stale.
proposal.cuts[1].expected.name="default:water_source"
assert(#freeminer_villagers.plan_native_pads({}, "house", {origin}, "alice")==0)
proposal.cuts[1].expected.name="default:dirt"
local rotated = freeminer_villagers.plan_native_pads({}, "house", {origin}, "alice",90)
assert(rotated and #rotated==1 and rotated[1].rotation==90)
assert(surveyed_floor[2].x==0 and surveyed_floor[2].z==1 and surveyed_floor[2].y==0)
print("native plot advisory validation passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testIdleGather()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(local now=100
local village={id="v",setup_actor="builder",meeting={x=0,y=0,z=0},
	stockpile={x=0,y=0,z=0},resource_areas={},jobs={},residents={
	resident_1={},resident_2={},resident_3={}}}
local apple_positions={{x=40,y=0,z=0},{x=2,y=0,z=0}}
local dropped_items={}
local scanned
local core_stubs={registered_nodes={air={walkable=false},["default:apple"]={
	walkable=true,on_dig=function() end}},
	registered_items={["default:apple"]={}},
	get_us_time=function() return now*1000000 end,
	find_nodes_in_area=function(minp,maxp,names)
		scanned={min=minp,max=maxp,names=names}
		return apple_positions
	end,
	get_node_or_nil=function(pos)
		if pos.x==2 or pos.x==40 or pos.x==50 then return {name="default:apple",param2=0} end
		return {name=pos.y<0 and "stone" or "air",param2=0}
	end,
	get_objects_inside_radius=function() return dropped_items end,
	is_protected=function() return false end,
	registered_items={ ["default:apple"]={} },
	pos_to_string=function(pos) return pos.x..","..pos.y..","..pos.z end,
	log=function() end,
}
for k,v in pairs(core_stubs) do core[k]=v end
core.native_village_idle_gather_reserve_area=function(api,id,current,work)
	local areas=current.resource_areas or {}
	local exists=false
	for _,area in ipairs(areas) do if area.id=="idle_gather" then exists=true end end
	if not exists and #areas >= (api.MAX_RESOURCE_AREAS or 32) then
		return nil,"resource area limit reached"
	end
	local minp={x=work.x-2,y=work.y-1,z=work.z-2}
	local maxp={x=work.x+2,y=work.y+2,z=work.z+2}
	for _,job in ipairs(current.jobs or {}) do
		if job.kind=="gather" and job.area_id=="idle_gather" and job.work_pos then
			for _,axis in ipairs({"x","y","z"}) do
				minp[axis]=math.min(minp[axis],job.work_pos[axis]-2)
				maxp[axis]=math.max(maxp[axis],job.work_pos[axis]+2)
			end
		end
	end
	local area={id="idle_gather",kind="wild_food",actor=current.setup_actor or "",
		min=minp,max=maxp}
	local replacement={}
	for _,existing in ipairs(areas) do
		if existing.id~="idle_gather" then replacement[#replacement+1]=api._copy(existing) end
	end
	replacement[#replacement+1]=area
	if #replacement>(api.MAX_RESOURCE_AREAS or 32) then
		return nil,"resource area limit reached"
	end
	if not api.set_resource_areas(id,replacement) then
		return nil,"could not register idle forage site"
	end
	return area
end
core.native_village_store_set_job_fields=function(id,job_id,fields)
	local job=village.jobs[job_id]
	if not job then return false end
	for key,value in pairs(fields) do job[key]=value end
	return true
end
core.native_village_store_append_job=function(id,job)
	job.id=#village.jobs+1
	village.jobs[#village.jobs+1]=job
	return job.id
end
freeminer_villagers={
	MAX_RESOURCE_AREAS=32,
	_load=function() return village end,
	_save=function() return true end,
	_copy=function(value)
		local result={};for key,child in pairs(value) do result[key]=child end;return result
	end,
	inside_village=function() return true end,
	is_safe_node_position=function() return true end,
	set_resource_areas=function(_,areas) village.resource_areas=areas;return true end,
	get_wild_food_nodes=function() return {{node="default:apple",drop="default:apple"}} end,
	get_wild_resource_nodes=function() return {} end,
	is_gather_site_avoided=function(_,pos)
		if pos.x==2 then return true end
		for _,job in ipairs(village.jobs) do
			if job.kind=="gather" and job.work_pos.x==pos.x and
					job.work_pos.y==pos.y and job.work_pos.z==pos.z then return true end
		end
		return false
	end,
	find_reachable_standing=function(_,work)
		return {x=work.x,y=work.y+1,z=work.z}
	end,
	inspect_resource_site=function(_,_,work,standing,expected)
		return {name=expected.name,param2=0,actor="builder",work=work,standing=standing}
	end,
	queue_gather=function(_,area,work,standing,name,planned,drop)
		local id=#village.jobs+1
		village.jobs[#village.jobs+1]={id=id,kind="gather",area_id=area,work_pos=work,
			target=standing,expected={name=name},planned=planned,drop_name=drop}
		return id
	end,
	is_food_resource=function(name) return name=="default:apple" end,
	resident_inventory_can_store=function() return true end,
	append_job_saved=function(current,job)
		job.id=#current.jobs+1
		current.jobs[#current.jobs+1]=job
		return job.id
	end,
}
ItemStack=function(value)
	local name,count=tostring(value):match("^(%S+)%s*(%d*)$")
	count=tonumber(count) or (name and 1 or 0)
	return {get_name=function() return name or "" end,
		get_count=function() return count end,
		is_empty=function() return not name or count==0 end}
end
core.native_village_register_idle_gather_planner_api(freeminer_villagers)
local queued=freeminer_villagers.plan_idle_gather("v","resident_1",{
	get_pos=function() return {x=0,y=0,z=0} end})
assert(queued==1,"idle resident should select a reachable forage candidate")
assert(scanned.max.x==24 and scanned.min.x==-24 and scanned.max.y==8 and scanned.min.y==-8,
	"idle forage should survey the expanded local area")
assert(village.jobs[1].work_pos.x==40,
	"candidate cursor should skip an avoided nearby node and continue surveying")
apple_positions={{x=50,y=0,z=0},{x=40,y=0,z=0}}
local second=freeminer_villagers.plan_idle_gather("v","resident_2",{
	get_pos=function() return {x=0,y=0,z=0} end})
assert(second==2 and #village.jobs==2,
	"a second idle resident should queue a distinct forage site while the first is active")
assert(village.jobs[1].area_id=="idle_gather" and
	village.jobs[2].area_id=="idle_gather" and
	village.resource_areas[1].min.x==38 and village.resource_areas[1].max.x==52,
	"the shared idle forage area should cover every queued site")
local dropped={}
function dropped:get_pos() return {x=45,y=0,z=0} end
function dropped:get_guid() return "food-drop-1" end
function dropped:get_luaentity()
	return {name="__builtin:item",itemstring="default:apple 2"}
end
dropped_items={dropped}
local recovered=freeminer_villagers.plan_idle_gather("v","resident_3",{
	get_pos=function() return {x=0,y=0,z=0} end})
assert(recovered==3 and village.jobs[3].loose_drop and
	village.jobs[3].harvest_phase=="harvested" and
	village.jobs[3].source_guid=="food-drop-1" and
	village.jobs[3].drop_name=="default:apple",
	"idle residents should claim useful nearby food drops as durable pickup jobs")
print("idle gather coverage checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testFlexibleBuild()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Flexible material allocation and per-cell road verification inputs.
local function copy(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, child in pairs(value) do result[key] = copy(child) end
	return result
end
local templates, stored = {}, {}
local function register(id, definition)
	if templates[id] then return false,"duplicate template" end
	templates[id] = copy(definition)
	return true
end
freeminer_villagers = {
	_copy=copy,
	register_build_template=register,
	get_build_template_definition=function(id) return templates[id] and copy(templates[id]) end,
	get_template_materials=function(id)
		local template = templates[id]
		if not template then return nil end
		local result = {}
		for _,step in ipairs(template.steps) do
			result[step.item] = (result[step.item] or 0)+1
		end
		return result
	end,
}
core.registered_nodes = {}
core.registered_items = {}
core.native_village_store_fields = nil
local function block(name, group)
	core.registered_nodes[name] = {walkable=true,node_box={type="regular"}}
	core.registered_items[name] = {type="node"}
	definitions_groups[name] = {[group]=1}
end
definitions_groups = {}
block("default:cobble","stone")
block("default:stonebrick","stone")
block("default:wood","wood")
block("default:pine_wood","wood")
block("default:gravel","gravel")
core.registered_items["beds:bed_bottom"] = {type="node"}
core.registered_nodes["beds:bed_bottom"] = {walkable=false}
core.get_item_group = function(name,group)
	return (definitions_groups[name] or {})[group] or 0
end
core.register_build_template = register
freeminer_villagers.register_build_template = register
core.native_village_register_flexible_identity_api(freeminer_villagers)
core.native_village_register_flexible_build_api(freeminer_villagers)
local api = freeminer_villagers
assert(register("test_house", {version=1,title="Test house",steps={
	{pos={x=0,y=0,z=0},support={x=0,y=-1,z=0},item="default:wood",node={name="default:wood"}},
	{pos={x=0,y=1,z=0},support={x=0,y=0,z=0},item="default:cobble",node={name="default:cobble"}},
	{pos={x=0,y=2,z=0},support={x=0,y=1,z=0},item="default:cobble",node={name="default:cobble"}},
	{pos={x=1,y=1,z=0},support={x=1,y=0,z=0},item="beds:bed_bottom",node={name="beds:bed_bottom"}},
}}))
local flexible_id = assert(api.register_flexible_build_template("test_house", {
	["default:wood"]={name="planks",groups={"wood"}},
	["default:cobble"]={name="masonry",groups={"stone"}},
}))
assert(api.build_template_is_flexible(flexible_id))
assert(api.get_template_materials(flexible_id)["default:cobble"] == 2)
local flexible_ready, flexible_bill = api.resolve_build_template_materials(flexible_id, {
	["default:pine_wood"]=1, ["default:stonebrick"]=2, ["beds:bed_bottom"]=1,
})
assert(flexible_ready and flexible_bill["default:pine_wood"] == 1 and
	flexible_bill["default:stonebrick"] == 2)
local supplied, bill, definition = api.resolve_build_template_materials("test_house", {
	["default:wood"]=1,["default:pine_wood"]=1,
	["default:cobble"]=1,["default:stonebrick"]=2,["beds:bed_bottom"]=1,
})
assert(supplied)
assert(bill["default:pine_wood"] == nil and bill["default:wood"] == 1)
assert(bill["default:stonebrick"] == 2)
local frozen_id, frozen_definition = api.freeze_resolved_build_template("test_house",definition)
assert(type(frozen_id) == "string" and frozen_id ~= flexible_id)
assert(frozen_id:sub(1, #flexible_id + 1) == flexible_id .. "_")
assert(api.get_build_template_definition(frozen_id) ~= nil)
-- The resolved node names and fixed bed survive independently of later stock.
definition = frozen_definition
assert(definition.steps[1].item=="default:wood" and definition.steps[1].node.name=="default:wood")
assert(definition.steps[2].item=="default:stonebrick")
assert(definition.steps[4].item=="beds:bed_bottom")
assert(definition.steps[4].node.name=="beds:bed_bottom")
-- A fragmented palette is allowed without losing exact per-cell assignments.
local mixed_ok, mixed_bill, mixed_def = api.resolve_build_template_materials("test_house", {
	["default:pine_wood"]=1,["default:wood"]=0,
	["default:cobble"]=1,["default:stonebrick"]=1,["beds:bed_bottom"]=1,
})
assert(mixed_ok and mixed_bill["default:cobble"]==1)
assert(mixed_bill["default:stonebrick"]==1)
assert(mixed_def.steps[2].node.name ~= mixed_def.steps[3].node.name or
	mixed_def.steps[2].node.name=="default:cobble")
assert(not api.resolve_build_template_materials("test_house",{}))
assert(register("road_test", {version=1,title="Road",steps={
	{pos={x=0,y=0,z=0},support={x=0,y=-1,z=0},item="default:gravel",node={name="default:gravel"}},
}}))
local link = {template="road_test",origin={x=10,y=1,z=10},cells={
	{x=10,y=1,z=10},{x=11,y=1,z=10},
}}
local road_id, road_definition, first_item = api.create_flexible_road_template(link, {
	["default:gravel"]=0,["default:cobble"]=1,["default:stonebrick"]=1,
})
assert(road_id and road_id ~= link.template)
assert(first_item=="default:cobble" or first_item=="default:stonebrick",
	"road_id="..tostring(road_id).." first="..tostring(first_item)..
	" s1="..tostring(road_definition and road_definition.steps[1] and
		road_definition.steps[1].item)..
	" s2="..tostring(road_definition and road_definition.steps[2] and
		road_definition.steps[2].item))
assert(road_definition.steps[1].node.name ~= road_definition.steps[2].node.name)
assert(road_definition.steps[1].pos.x==0 and road_definition.steps[2].pos.x==1)
assert(api.can_supply_road_materials(2,{["default:stonebrick"]=2}))
-- Both stair and level policies register without renaming the legacy IDs.
block("default:stone","stone")
local variant_base = {version=1,title="Variant",steps={{
	pos={x=0,y=0,z=0},item="default:wood",node={name="default:wood"}},}}
assert(register("test_variant_house",variant_base))
local variant_stairs = copy(variant_base)
table.insert(variant_stairs.steps,{pos={x=-1,y=-1,z=0},
	item="default:cobble",node={name="default:cobble"}})
assert(register("test_variant_house_stairs",variant_stairs))
api._house_plank_templates = {["default:wood"]="test_variant_house_stairs"}
core.register_on_mods_loaded = function(callback) callback() end
core.native_village_register_flexible_build_api(freeminer_villagers)
local family = api._house_variant_families.test_variant_house_stairs_flexible
assert(family and #family==2 and family[1]=="test_variant_house_stairs_flexible" and
	family[2]=="test_variant_house_flexible")
assert(api._house_plank_templates["default:wood"]=="test_variant_house_stairs_flexible")
assert(api.build_template_is_flexible(family[1]) and
	api.build_template_is_flexible(family[2]))
assert(#templates.test_variant_house.steps==1 and
	#templates.test_variant_house_stairs.steps==2)
print("flexible construction palettes and road surfaces passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testBootstrapPaths()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Run from the repository root with lua.
local village = {id="v",stockpile_start=false,setup_actor="village",meeting={x=0,y=1,z=0},
	resource_areas={},projects={}}
local admitted = 0
local core_stubs = {
	get_node_or_nil=function() return {name="default:gravel"} end,
	is_protected=function() return false end,
	native_village_store_field=function(_, field) return village[field] end,
}
for k,v in pairs(core_stubs) do core[k]=v end
freeminer_villagers = {
	_load=function() return village end,
	get_template_bounds=function() return {min_x=0,max_x=3,min_y=0,max_y=0,min_z=0,max_z=0} end,
	get_template_materials=function() return {} end,
	is_safe_node_position=function() return true end,
	set_resource_areas=function(_, areas) village.resource_areas=areas; return true end,
	set_village_entrance=function(_, origin) village.entrance=origin; return true end,
	add_build_project=function(_, template, origin)
		admitted=admitted+1
		village.projects[template]={template=template,origin=origin,complete=false}
		return nil, "job deferred"
	end,
}
core.native_village_register_bootstrap_paths_api(freeminer_villagers)
local plan = freeminer_villagers.plan_bootstrap_paths
village.pending_house_plot = {template="starter_house"}
plan("v")
assert(admitted == 0 and not village.projects.starter_path,
	"bootstrap road must wait while a house plot depends on a surveyed approach")
village.pending_house_plot = nil
village.service_paths = {field={project_id="9",ready=false,blocked=false}}
plan("v")
assert(admitted == 0 and not village.projects.starter_path,
	"bootstrap road must wait while a resource service path owns the material budget")
village.service_paths = {}
plan("v")
assert(admitted == 1 and village.projects.starter_path)
plan("v")
assert(admitted == 1 and #village.resource_areas == 0)
-- Another admitted starter project must not suppress a missing road.
village.projects.bootstrap_furnace={template="bootstrap_furnace",complete=false,
	origin={x=20,y=1,z=20}}
village.projects.starter_path = nil
plan("v")
local road = assert(village.projects.starter_path)
assert(admitted == 2 and not road.complete)
-- A completed road must register even when a pending house needs to claim it
-- as its access anchor. The pending plan still blocks optional lighting work.
road.complete = true
village.projects.bootstrap_furnace = nil
village.pending_house_plot = {template="starter_house"}
plan("v")
assert(admitted == 2 and #village.resource_areas == 1 and
	village.resource_areas[1].kind == "road" and not village.projects.starter_lighting,
	"completed starter road must register before a house grade can finish")
village.pending_house_plot = nil
village.service_paths = {field={project_id="9",ready=false,blocked=false}}
plan("v")
assert(admitted == 2 and #village.resource_areas == 1 and
	not village.projects.starter_lighting,
	"pending resource routes may defer lighting but must retain the registered road")
village.service_paths = {}
plan("v")
assert(admitted == 3 and village.projects.starter_lighting)
assert(#village.resource_areas == 1 and village.resource_areas[1].kind == "road")
assert(village.entrance and village.entrance.x == -4)
plan("v")
assert(admitted == 3 and #village.resource_areas == 1)
print("bootstrap path planning checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testGalleryShift()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Native gallery shift advice validates results without loading delivery workflows.
local resident = {inventory={["default:cobble"]=4},carried=""}
local worker = {village="village",resident="miner",object={
	get_pos=function() return {x=8,y=1,z=0} end,
}}
local village = {id="village",residents={miner=resident}}
local api = {
	get=function() return village end,
	gallery_plan_return_position=function() return {x=0,y=1,z=0} end,
	gallery_ore_drops={},
}
freeminer_villagers = api

local plan = {id="gallery_1",column=1,phase="lower",length=3,
	start={x=0,y=0,z=0},direction_x=1,direction_z=0,actor="alice"}
local core_stubs = {
	get_node_or_nil=function(pos)
		if pos.y == 1 then
			if pos.x == 1 then return {name="default:stone"} end
			if pos.x == 2 then return {name="example:unsupported"} end
			if pos.x == 3 then return {name="default:stone"} end
		end
		return {name="air"}
	end,
}
for k,v in pairs(core_stubs) do core[k]=v end
local native_result
core.native_village_plan_mine_shift = function() return native_result end

core.native_village_register_gallery_shift_api(api)

local cuts = api.gallery_shift_cut_preview(plan)
assert(cuts and #cuts == 1 and cuts[1].node == "default:stone",
	"an unsupported preview node must stop after the valid prefix")

for _, action in ipairs({"work","resupply","return","evacuate","blocked"}) do
	native_result = {action=action,admitted_cuts=1,reason="test",deficits={}}
	local decision, detail = api.evaluate_gallery_shift(village,plan,worker)
	assert(decision and decision.action == action and decision.resident_id == "miner" and
		decision.worker == worker, detail or ("valid native action rejected: " .. action))
end

native_result = true
local decision, detail = api.evaluate_gallery_shift(village,plan,worker)
assert(not decision and detail, "a boolean native result was accepted")
native_result = {action=true,admitted_cuts=1,reason="test",deficits={}}
decision, detail = api.evaluate_gallery_shift(village,plan,worker)
assert(not decision and detail == "native shift budget returned malformed advice",
	"a boolean native action was accepted")
native_result.action = "unknown"
decision, detail = api.evaluate_gallery_shift(village,plan,worker)
assert(not decision and detail == "native shift budget returned malformed advice",
	"an unknown native action was accepted")

-- Cargo resupply forwards the forced-delivery flag without loading delivery code.
local delivery_args
api.queue_delivery = function(...)
	delivery_args = {n=select("#",...),...}
	return "delivery_job"
end
assert(resident.carried == "" and resident.inventory["default:cobble"] > 0 and
	api.gallery_shift_worker_available("village",worker) == resident,
	"cargo-resupply fixture is not an available worker with deliverable inventory")
local queued = api.gallery_shift_resupply("village","miner","cargo_capacity","alice")
assert(queued == "delivery" and delivery_args and delivery_args.n == 5,
	"cargo resupply did not make the direct five-argument delivery request")
assert(delivery_args[1] == "village" and delivery_args[2] == "miner" and
	delivery_args[3] == "alice" and delivery_args[4] == nil and delivery_args[5] == true,
	"cargo resupply lost the explicit forced-delivery argument")

print("gallery shift validation, preview, and cargo resupply checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testFlexibleIdentity()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(local function copy(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, entry in pairs(value) do result[key]=copy(entry) end
	return result
end
local templates = {}
local function valid_id(id)
	return type(id)=="string" and #id>0 and #id<=64 and
		id:match("^[%w_%.:%-/]+$") ~= nil
end
local function register(id, definition)
	if not valid_id(id) then return false,"invalid concrete template ID" end
	if templates[id] then return false,"duplicate template" end
	templates[id]=copy(definition)
	return true
end
freeminer_villagers = {
	_copy=copy,register_build_template=register,
	get_build_template_definition=function(id, saved)
		if not templates[id] and saved then register(id,saved) end
		return templates[id] and copy(templates[id])
	end,
	get_template_materials=function(id)
		local result = {}
		for _,step in ipairs((templates[id] or {}).steps or {}) do
			result[step.item]=(result[step.item] or 0)+1
		end
		return next(result) and result or nil
	end,
}
local groups = {}
core.registered_nodes = {}
core.registered_items = {}
core.get_item_group = function(name, group)
	return ((groups[name] or {})[group]) or 0
end
local function block(name, group)
	core.registered_nodes[name]={walkable=true,node_box={type="regular"}}
	core.registered_items[name]={type="node"}
	groups[name] = {[group]=1}
end
for _,spec in ipairs({{"default:wood","wood"},{"default:pine_wood","wood"},
		{"default:cobble","stone"},{"default:stonebrick","stone"}}) do
	block(spec[1],spec[2])
end
local api = freeminer_villagers
core.native_village_register_flexible_identity_api(api)
core.native_village_register_flexible_build_api(api)

local function register_base()
	assert(register("identity_house",{version=1,title="Identity",steps={
		{pos={x=0,y=0,z=0},item="default:wood",node={name="default:wood"}},
		{pos={x=0,y=1,z=0},item="default:cobble",node={name="default:cobble"}},
	}}))
	assert(api.register_flexible_build_template("identity_house",{
		["default:wood"]={name="planks",groups={"wood"}},
		["default:cobble"]={name="masonry",groups={"stone"}},
	}))
end
local function resolve(stock)
	local supplied,bill,definition,reason=api.resolve_build_template_materials("identity_house",stock)
	assert(supplied,reason)
	return definition
end
register_base()
local first_definition=resolve({["default:wood"]=1,["default:cobble"]=1})
local first_id,saved=assert(api.freeze_resolved_build_template("identity_house",first_definition))
local same_id=api.freeze_resolved_build_template("identity_house",copy(first_definition))
assert(same_id==first_id,"identical concrete definitions should share their digest")

-- Schema maps are canonical; the ordered construction steps are not reordered.
local ordered={version=1,steps={{pos={x=0,y=0,z=0},item="default:wood"},{item="default:cobble"}}}
local shuffled={steps={{item="default:cobble"},{item="default:wood",pos={z=0,y=0,x=0}}},version=1}
local repeated, ordered_error=api.concrete_template_identity("identity_house",ordered)
assert(repeated,ordered_error)
local shuffled_id,shuffled_error=api.concrete_template_identity("identity_house",shuffled)
assert(shuffled_id,shuffled_error)
assert(repeated~=shuffled_id,
	"step order must change the concrete construction identity")
local map_order={steps={{item="default:wood",pos={z=0,y=0,x=0}},
	{item="default:cobble"}},version=1}
assert(repeated==api.concrete_template_identity("identity_house",map_order),
	"map insertion order must not change the identity")
local cyclic={version=1};cyclic.loop=cyclic
assert(not api.concrete_template_identity("identity_house",cyclic),
	"cyclic template data must not recurse or register")

-- Recreate the process-local policy and registry but not the saved project's
-- lazily materialized definition. A different palette must not steal its ID.
templates={}
core.native_village_register_flexible_build_api(api)
register_base()
local other_definition=resolve({["default:pine_wood"]=1,["default:stonebrick"]=1})
local other_id=assert(api.freeze_resolved_build_template("identity_house",other_definition))
assert(other_id~=first_id,"restart palette generation collided with a saved material plan")
local restored=api.get_build_template_definition(first_id,saved)
assert(restored and restored.steps[1].item=="default:wood",
	"saved material palette was overwritten during restoration")
local duplicate_id=api.freeze_resolved_build_template("identity_house",copy(other_definition))
assert(duplicate_id==other_id,"same post-restart palette should not duplicate registration")
assert((templates[other_id] or {}).steps and #other_id<=64 and valid_id(other_id))
local long_base="starter_house_acacia_wood_stairs_flexible"
assert(#long_base>39)
local long_definition={version=1,steps={{item="default:wood"}}}
local long_id,long_error=api.concrete_template_identity(long_base,long_definition)
assert(type(long_id)=="string" and #long_id==64 and valid_id(long_id),
	"long prefixes must still produce a valid 64-byte durable ID: "..tostring(long_error))
assert(long_id:sub(1,39)==long_base:sub(1,39) and long_id:sub(40,40)=="_",
	"the bounded durable ID must retain the starter family prefix")
local long_digest=long_id:sub(41)
assert(#long_digest==24 and long_digest:match("^[0-9a-f]+$"),
	"the complete canonical digest suffix must be retained")
local managed_project={template=long_id}
assert(managed_project.template:match("^starter_house"),
	"the starter construction manager prefix must match bounded flexible IDs")
local changed_base=long_base.."_alternate"
local changed_id=assert(api.concrete_template_identity(changed_base,long_definition))
assert(changed_base:sub(1,39)==long_base:sub(1,39) and changed_id~=long_id,
	"the complete base ID, not only its visible prefix, must affect the identity")
print("restart-stable concrete template identities passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testFieldExpansion()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Run from the repository root with lua.
local village
local irrigation = true
local path = true
local protected = false
local path_batches = 0
local path_batch_targets = 0
local path_batch_positions
local path_single_calls = 0
local core_stubs = {
	registered_nodes={air={buildable_to=true,walkable=false}},
	get_node_or_nil=function(pos)
		return {name=pos.y==1 and "default:dirt" or "air",param2=0}
	end,
	get_item_group=function(name,group)
		return group=="soil" and name=="default:dirt" and 1 or 0
	end,
	is_protected=function() return protected end,
	native_mob_has_ground_path=function() path_single_calls=path_single_calls+1; return path end,
	native_mob_has_ground_paths=function(_, targets)
		path_batches=path_batches+1
		path_batch_targets=#targets
		path_batch_positions=targets
		local routes={}
		for i=1,#targets do routes[i]=path end
		return routes
	end,
}
for k,v in pairs(core_stubs) do core[k]=v end

core.native_village_store_set_village_fields = function(_, fields)
	for key, value in pairs(fields) do village[key] = value end
	return true
end

local function copy(value)
	if type(value)~="table" then return value end
	local result={} for k,v in pairs(value) do result[k]=copy(v) end return result
end
freeminer_villagers = {
	_copy=copy,
	is_safe_node_position=function(pos)
		return type(pos)=="table" and pos.x~=nil and pos.y~=nil and pos.z~=nil
	end,
	_load=function() return village end,
	_save=function(value) village=value; return true end,
	area_for=function(record,id)
		for _,area in ipairs(record.resource_areas) do if area.id==id then return area end end
	end,
	inside_village=function() return true end,
	get_template_bounds=function() return nil end,
	default_wheat_irrigation_near=function() return irrigation end,
	is_default_crop_climate_suitable=function() return true end,
	find_standing=function(pos) return {x=pos.x,y=pos.y,z=pos.z} end,
	line_to_node_clear=function() return true end,
	set_resource_areas=function(_, areas, expansion)
		if #areas>8 then return false end
		village.resource_areas=areas
		if expansion then
			village.field_expansions=village.field_expansions or {}
			village.field_expansions[expansion.id]={parent=expansion.parent}
			village.next_field_expansion=expansion.next_sequence
			village.field_expansion_cursor=expansion.cursor
			village.last_field_expansion=expansion.observed_at
			village.food.field_low_checks=0
		end
		return true
	end,
}
core.native_village_register_field_expansion_api(freeminer_villagers)
local api=freeminer_villagers
local function reset(fields)
	village={id="v",setup_actor="alice",stockpile_start=false,projects={},
		resource_areas=fields or {{id="original",kind="field",actor="alice",
			min={x=0,y=1,z=0},max={x=3,y=1,z=0}}},food={}}
	irrigation=true path=true protected=false
	path_batches=0 path_batch_targets=0 path_batch_positions=nil path_single_calls=0
end
local short_food={reliable=true,residents=2,daily_budget=6,meals=1}
reset()
assert(not api.observe_food_reserve("v",short_food,0))
assert(village.food.field_low_checks==1 and #village.resource_areas==1)
assert(not api.observe_food_reserve("v",short_food,0))
assert(village.food.field_low_checks==1,"duplicate timestamps must not add a shortage check")
assert(not api.observe_food_reserve("v",short_food,60))
assert(village.food.field_low_checks==2 and #village.resource_areas==1)
local id,area=api.observe_food_reserve("v",short_food,120)
assert(id=="field_ext_1" and area.kind=="field")
assert(path_batches==1 and path_batch_targets==2 and path_single_calls==0)
assert(path_batch_positions[1].x==4 and path_batch_positions[2].x==5 and
	path_batch_positions[1].z==0 and path_batch_positions[2].z==0)
assert(area.min.x==4 and area.max.x==5 and area.min.z==0 and area.max.z==0 and
	#village.resource_areas==2)
assert(village.food.field_low_checks==0 and village.field_expansions.field_ext_1.parent=="original")
-- A healthy budget clears the deficit counter. Uncertain pending transfers
-- also do not count as a reliable shortage or trigger admission.
local enough={reliable=true,residents=2,daily_budget=6,meals=6}
api.observe_food_reserve("v",enough,180)
assert(village.food.field_low_checks==0)
api.observe_food_reserve("v",short_food,240)
local uncertain={reliable=false,residents=2,daily_budget=6,meals=0}
api.observe_food_reserve("v",uncertain,300)
assert(village.food.field_low_checks==0)
local second=assert(api.designate_food_field("v","field_ext_1"))
assert(second=="field_ext_2")
assert(not api.designate_food_field("v","field_ext_2"))
assert(not api.observe_food_reserve("v",short_food,20000))

reset()
protected=true
assert(not api.designate_food_field("v","original"))
protected=false
irrigation=false
assert(not api.designate_food_field("v","original"))
irrigation=true
path=false
assert(not api.designate_food_field("v","original"))
path=true
reset({{id="original",kind="field",actor="other",
	min={x=0,y=1,z=0},max={x=3,y=1,z=0}}})
assert(not api.designate_food_field("v","original"))
reset()
core.native_mob_has_ground_paths=nil
assert(api.designate_food_field("v","original"))
assert(path_single_calls==2,"rejected batch API must retain single-route fallback")
reset({})
assert(not api.observe_food_reserve("v",short_food,0))
assert(not api.observe_food_reserve("v",short_food,60))
assert(not api.observe_food_reserve("v",short_food,120))
assert(village.food.field_low_checks==3 and #village.resource_areas==0)
print("field expansion food, irrigation, protection and route checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testBootstrapFood()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Run from the repository root with lua.
local village = {id="v",stockpile_start=false,setup_actor="village",meeting={x=0,y=1,z=0},
	stockpile={x=0,y=1,z=0},resource_areas={},projects={}}
local registered, planned, configured = {}, 0, 0
local core_stubs = {
	registered_nodes={["default:furnace"]={}}, registered_items={["default:furnace"]={},
		["default:stone"]={}, ["default:water_source"]={}},
	register_on_mods_loaded=function(fn) fn() end,
	get_node_or_nil=function(p) return {name=p.y == 0 and "soil" or "air"} end,
	get_item_group=function(name, group) return name == "soil" and group == "soil" and 1 or 0 end,
	is_protected=function() return false end,
}
for k,v in pairs(core_stubs) do core[k]=v end
core.native_village_store_set_village_fields = function(_, fields)
	for key, value in pairs(fields) do village[key] = value end
	return true
end
core.native_village_store_field = function(_, field) return village[field] end
core.native_village_store_append_job = function(_, job)
	job.id = #(village.jobs or {}) + 1
	village.jobs = village.jobs or {}
	village.jobs[#village.jobs + 1] = job
	return job.id
end

freeminer_villagers = {
	_load=function() return village end, _save=function() end,
	register_build_template=function(id, def) registered[id]=def end,
	get_template_materials=function(id) return registered[id] and {["default:furnace"]=1} end,
	get_template_bounds=function() return {min_x=0,max_x=0,min_y=0,max_y=0,min_z=0,max_z=0} end,
	is_safe_node_position=function() return true end,
	inside_village=function() return true end,
	default_wheat_irrigation_near=function() return true end,
	set_resource_areas=function(_, areas) village.resource_areas=areas; return true end,
	survey_resource_area=function() return {matches={{pos={x=1,y=0,z=1}}},next_cursor=nil} end,
	add_build_project=function(_, template, origin)
		planned=planned+1
		local key = template == "bootstrap_furnace" and "furnace" or "cistern"
		village.projects[key]={template=template,origin=origin,complete=false}
		-- The project can be durable before its first job becomes available.
		return nil, "job deferred"
	end,
	set_default_furnace=function(_, pos)
		configured=configured+1; village.furnace=pos; return true
	end,
}
core.native_village_register_bootstrap_food_api(freeminer_villagers)
local api = freeminer_villagers
assert(registered.bootstrap_furnace and registered.bootstrap_furnace.steps[1].item == "default:furnace")
for _ = 1, 4 do api.plan_bootstrap_food("v") end
assert(planned == 2 and not village.furnace and village.projects.furnace and
	village.projects.cistern, "furnace and cistern prerequisites should stay durable")
assert(#village.resource_areas == 1 and village.resource_areas[1].kind == "field")
local area = village.resource_areas[1]
assert(not (area.min.x <= 0 and area.max.x >= 0 and area.min.z <= 0 and area.max.z >= 0))
village.projects.furnace.complete = true
api.plan_bootstrap_food("v")
assert(configured == 1 and village.furnace and planned == 2)
api.plan_bootstrap_food("v")
assert(configured == 1 and planned == 2)
assert(registered.bootstrap_cistern and #registered.bootstrap_cistern.steps == 5)
assert(registered.bootstrap_cistern.steps[1].item == "default:stone")
assert(registered.bootstrap_cistern.steps[4].item == "default:water_source",
	"cistern center must be placed before its last wall closes the access side")
assert(registered.bootstrap_cistern.steps[5].item == "default:stone")
village.resource_areas = {}
village.projects = {}
api.add_build_project=function(_,template,origin)
	planned=planned+1
	local key=template=="bootstrap_furnace" and "furnace" or "cistern"
	village.projects[key]={template=template,origin=origin,complete=false}
	return nil,"job deferred"
end
api.default_wheat_irrigation_near = function() return false end
api.plan_bootstrap_food("v")
assert(planned == 3 and village.projects.cistern.template == "bootstrap_cistern")
assert(village.projects.cistern.origin.x == 8 and village.projects.cistern.origin.z == 0,
	"cistern must leave room around the starter furnace worksite")
api.plan_bootstrap_food("v")
assert(planned == 3)
village.projects.cistern.id = "cistern"
village.projects.cistern.origin = {x=6,y=1,z=0}
village.projects.cistern.complete = true
village.bootstrap_field_cursor = 2000
api.default_wheat_irrigation_near = function(p) return p.x >= 4 and p.x <= 8 end
api.plan_bootstrap_food("v")
assert(village.bootstrap_field_anchor == "cistern" and #village.resource_areas == 1)
assert(village.resource_areas[1].min.x >= 3 and village.resource_areas[1].max.x >= 6)

-- A normal dirt-with-grass turf block above irrigated soil must become a
-- clearance job instead of making every bootstrap field survey come up empty.
village.resource_areas = {{id="quarry",kind="stone",actor="village",
	min={x=-8,y=0,z=-8},max={x=16,y=1,z=8}}}
village.projects = {cistern={id="cistern",template="bootstrap_cistern",
	origin={x=6,y=1,z=0},complete=true}}
village.furnace = {x=3,y=1,z=0}
village.bootstrap_field_anchor = nil
village.bootstrap_field_cursor = 0
village.jobs = {}
api._copy = function(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, child in pairs(value) do result[key] = api._copy(child) end
	return result
end
api._save = function() return true end
api.find_standing = function(pos) return {x=pos.x,y=pos.y+0.9,z=pos.z} end
api.inspect_resource_site = function(_, _, work, standing)
	return {name="default:dirt_with_grass",param2=0,actor="village",
		work=work,standing=standing}
end
api.is_bootstrap_clearable = function(node)
	return node and node.name == "default:dirt_with_grass"
end
api.append_job_saved = function(current, job)
	job.id = #current.jobs + 1
	current.jobs[#current.jobs + 1] = job
	return job.id
end
core.get_node_or_nil = function(pos)
	if pos.y == 0 then return {name="soil"} end
	if pos.y == 1 then return {name="default:dirt_with_grass"} end
	return {name="air"}
end
api.default_wheat_irrigation_near = function() return true end
api.plan_bootstrap_food("v")
assert(village.bootstrap_field_clearance and
	village.bootstrap_field_clearance.cover == "default:dirt_with_grass" and
	#village.jobs == 1 and village.jobs[1].managed_adapter == "field_flora" and
	#village.resource_areas == 2,
	"bootstrap should clear irrigated turf even inside the stone survey footprint")
-- When terrain blocks the cistern, schedule its clearance through the same
-- durable work chain used for starter plots instead of abandoning the site.
village.resource_areas = {}
village.projects = {}
village.bootstrap_field_clearance = nil
village.stockpile_start = true
api.default_wheat_irrigation_near = function() return false end
api.add_build_project = function(_, template)
	assert(template == "bootstrap_cistern")
	return nil, "construction clearance is occupied"
end
local clearance_request
api.start_bootstrap_clearance = function(id, site, template, bounds)
	clearance_request = {id=id,site=site,template=template,bounds=bounds}
	return true
end
local _, reason = api.plan_bootstrap_food("v")
assert(reason == "cistern site clearance queued" and clearance_request and
	clearance_request.id == "v" and clearance_request.template == "bootstrap_cistern",
	"reason=" .. tostring(reason) .. " clearance=" ..
	tostring(clearance_request ~= nil) .. " planned=" .. tostring(planned) ..
	" start=" .. type(api.start_bootstrap_clearance))

-- An unloaded soil candidate inside a stone-area footprint must be rejected
-- without indexing the missing node; later loaded soil can still start a field.
village.resource_areas = {{id="quarry",kind="stone",actor="village",
	min={x=-32,y=-16,z=-32},max={x=32,y=16,z=32}}}
village.projects = {}
village.bootstrap_field_cursor = 120
village.bootstrap_field_anchor = nil
village.jobs = {}
api.default_wheat_irrigation_near = function() return true end
core.get_node_or_nil = function(pos)
	if pos.x == -3 and pos.y == -2 and pos.z == -3 then return nil end
	return {name=pos.y <= -1 and "soil" or "air"}
end
api.plan_bootstrap_food("v")
local found_field = false
for _, area in ipairs(village.resource_areas) do
	if area.kind == "field" then found_field = true; break end
end
assert(found_field, "bootstrap should skip an unloaded candidate and continue surveying soil")

-- A stale incomplete cistern project with no active cursor must not block
-- trying the remaining nearby candidates after its first cell changed.
print("bootstrap food planning checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}



	void testDefaultTools()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(freeminer_villagers = {
	get_stockpile = function(_, actor)
		if actor == "hoe" then return {"farming:hoe_steel"} end
		return {"default:steel_sword"}
	end,
	get_stockpile_slot_locks = function() return {false} end,
	find_processing_recipe = function(inputs, output, count)
		if output == "default:furnace" and inputs["default:cobble"] == 8 and
				count == 1 then
			return {output=output,inputs=inputs}
		end
		if output == "default:wood" and count == 1 and
				(inputs == "default:tree" or type(inputs)=="table" and
				(inputs["default:tree"] == 1 or inputs["stairs:slab_wood"] == 2)) then
			return {output=output,inputs=inputs}
		end
	end,
}
local core_stubs = {
	native_mob_sword_rank = function(value)
		if value == "default:steel_sword" then return 7, 1.0, value end
	end,
	native_mob_is_farming_hoe = function(value)
		return value == "farming:hoe_steel"
	end,
	native_mob_best_stockpile_hoe = function(stock, locks, tiers, tier_count)
		assert(stock[1] == "farming:hoe_steel" and not locks[1] and
			tiers["farming:hoe_steel"] == 3 and tier_count == 3)
		return "farming:hoe_steel"
	end,
	native_mob_best_stockpile_sword = function(stock, locks)
		assert(stock[1] == "default:steel_sword" and not locks[1])
		return "default:steel_sword", 7, 1.0
	end,
	native_mob_next_hoe_upgrade = function(api, village_id, tiers)
		assert(village_id == "v" and tiers[1] == "farming:hoe_wood" and
			api.tool_recipe_options)
		return "farming:hoe_steel", {["default:steel_ingot"]=1}
	end,
	native_mob_next_sword_upgrade = function(api, village_id)
		assert(village_id == "v" and api.tool_recipe_options and
			api.can_source_tool_ingredient)
		return "default:steel_sword", {["default:steel_ingot"]=1}, 2
	end,
	native_mob_plan_guard_weapon = function(api, village_id)
		assert(village_id == "v" and api.best_stockpile_sword)
		return 42
	end,
	native_mob_connect_lumber_chain = function(api, village_id, actor, tree, plank,
			gather_id)
		assert(village_id == "v" and actor == "builder" and
			tree == "default:tree" and plank == "default:wood" and gather_id == 7)
		return true
	end,
	native_mob_register_tool_recipe_api = function(api, trees, restock, furnace_outputs)
		api.tool_recipe_options = function(name, village)
			if name == "beds:bed_bottom" and core.registered_items["wool:white"] then
				return {{["wool:white"]=3,[(village or {}).building_wood or "default:wood"]=3}}
			end
			if restock[name] then return restock[name] end
			local tree=trees[name]
			if tree and core.registered_items[tree] and
					api.find_processing_recipe(tree,name,1) then
				return {{[tree]=1}}
			end
			if not core.registered_items[name] or
					type(core.get_all_craft_recipes)~="function" then return nil end
			local options={}
			for _,recipe in ipairs(core.get_all_craft_recipes(name) or {}) do
				local items=recipe.items
				if (recipe.method or "normal")=="normal" and type(items)=="table" and
						next(recipe.replacements or {})==nil then
					local inputs,valid={},true
					for index,item in ipairs(items) do
						if index>20 then valid=false;break end
						if item~="" then
							if not core.registered_items[item] then valid=false;break end
							inputs[item]=(inputs[item] or 0)+1
						end
					end
					if valid and next(inputs) and api.find_processing_recipe(inputs,name,1) then
						options[#options+1]=inputs
					end
				end
			end
			return #options>0 and options or nil
		end
		api.can_source_tool_ingredient=function(name,village_id,village)
			village=village or {}
			if name=="default:wood" or name=="default:junglewood" or
					name=="default:pine_wood" or name=="default:acacia_wood" or
					name=="default:aspen_wood" or name=="default:stick" or
					name=="default:cobble" or name=="default:stone" then return true end
			for _,drop in pairs(api.gallery_ore_drops or {}) do
				if drop==name then return true end
			end
			if furnace_outputs[name] then
				local furnace=api.get_default_furnace and village_id and
					api.get_default_furnace(village_id)
				local lump=name:gsub("_ingot$","_lump")
				return furnace~=nil and core.registered_items[lump]~=nil
			end
			return api.tool_recipe_options(name,village)~=nil
		end
	end,
	registered_items = {
		["default:furnace"]={type="node"},
		["default:cobble"]={type="node"},
		["default:wood"]={type="node"},
		["default:tree"]={type="node"},
		["stairs:slab_wood"]={type="node"},
	},
	get_all_craft_recipes = function(name)
		if name == "default:furnace" then
			return {{method="normal",items={
				"default:cobble","default:cobble","default:cobble",
				"default:cobble","","default:cobble",
				"default:cobble","default:cobble","default:cobble",
			}}}
		end
		assert(name == "default:wood")
		-- The recycling recipe is deliberately first; sustainable lumber must
		-- remain the selected source for a wood shortage.
		return {{method="normal",items={"stairs:slab_wood","stairs:slab_wood"}},
			{method="normal",items={"default:tree"}}}
	end,
	get_item_group = function() return 0 end,
}
for k,v in pairs(core_stubs) do core[k]=v end

local tools = core.native_village_register_default_tools_api(
	freeminer_villagers, {}, { ["default:wood"]="default:tree" },
	function(value) return value end)
assert(tools.connect_lumber_chain("v", "builder", "default:tree", "default:wood", 7))
local damage, interval, name = freeminer_villagers.sword_rank("default:steel_sword")
assert(damage == 7 and interval == 1.0 and name == "default:steel_sword",
	"sword ranking should delegate combat statistics to the native API")
assert(freeminer_villagers.is_farming_hoe("farming:hoe_steel"),
	"farming hoe validation should delegate to the native API")
assert(freeminer_villagers.best_stockpile_hoe("v", "hoe") == "farming:hoe_steel")
local upgrade, upgrade_recipe = freeminer_villagers.next_hoe_upgrade("v")
assert(upgrade == "farming:hoe_steel" and upgrade_recipe["default:steel_ingot"] == 1)
local sword, sword_damage, sword_interval =
	freeminer_villagers.best_stockpile_sword("v", "swords")
assert(sword == "default:steel_sword" and sword_damage == 7 and sword_interval == 1.0)
local sword_upgrade, sword_recipe, guards =
	freeminer_villagers.next_sword_upgrade("v")
assert(sword_upgrade == "default:steel_sword" and
	sword_recipe["default:steel_ingot"] == 1 and guards == 2)
assert(freeminer_villagers.plan_guard_weapon("v") == 42)
	local options = assert(tools.recipes_for_output("default:furnace", {}),
	"node outputs with a game-defined normal recipe should enter production planning")
assert(#options == 1 and options[1]["default:cobble"] == 8)
assert(freeminer_villagers.can_source_tool_ingredient("default:stick"),
	"common tool ingredients should have a native source classification")
assert(freeminer_villagers.can_source_tool_ingredient("default:furnace"),
	"registered craft recipes should be available to the native source classifier")
assert(not freeminer_villagers.can_source_tool_ingredient("default:unknown"),
	"unregistered ingredients should not be sourceable")
local wood_options=assert(tools.recipes_for_output("default:wood",{}))
assert(#wood_options==1 and wood_options[1]["default:tree"]==1,
	"wood production must prefer logs over a recycled plank/slab cycle")
return true
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testJobRecoveryCommittedPlant()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- A committed planting is already reconciled; repeated claims must not
-- rewrite/log the same planted intent on every worker pass.
local saved = 0
local core_stubs = {
	get_node_or_nil = function() return {name="farming:seed_wheat",param2=0} end,
	is_protected = function() return false end,
}
for k,v in pairs(core_stubs) do core[k]=v end
freeminer_villagers = {
	_copy = function(value)
		if type(value) ~= "table" then return value end
		local result = {}
		for key, child in pairs(value) do result[key] = freeminer_villagers._copy(child) end
		return result
	end,
	_position = function(value) return value end,
	_save = function() saved = saved + 1; return true end,
	is_safe_node_position = function() return true end,
}
core.native_village_register_job_recovery_api(freeminer_villagers)
local job = {id=1,kind="plant_wheat",resident="farmer",
	plant_phase="committed",seed_before="farming:seed_wheat",
	work_pos={x=0,y=0,z=0}}
local village = {id="v",jobs={job},residents={farmer={carried=""}}}
local ok, changed = freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and changed == false and saved == 0,
	"a committed planting must not be re-recovered or rewritten")
print("committed planting recovery checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testRoomMaterialFamily()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(freeminer_villagers = {}
-- core is the real engine table in this test
core.native_village_register_room_extension_api(freeminer_villagers)
local api = freeminer_villagers
api._room_extension_plank_templates.house_flexible = "room_flexible"
local resolved = api.room_extension_material_template({
	template = "house_flexible_0123456789abcdef01234567",
	base_template = "house_flexible",
})
assert(resolved == "room_flexible", "hashed frozen IDs must use their durable base template")
api._room_extension_plank_templates.legacy_flexible = "legacy_room"
assert(api.room_extension_material_template({template="legacy_flexible_1"})=="legacy_room",
	"legacy numeric IDs must remain compatible")
api.house_layout_alternatives = function(source)
	assert(source=="stair_flexible")
	return {"stair_flexible","compact_flexible"}
end
api.register_room_extension_family("stair_flexible","family_room_flexible")
for _,alias in ipairs({"stair_flexible","stair","compact_flexible","compact"}) do
	assert(api._room_extension_plank_templates[alias]=="family_room_flexible",
		"every family member and raw alias must resolve the room extension")
end
local compact = api.room_extension_material_template({
	template="compact_flexible_0123456789abcdef01234567",
	base_template="compact_flexible",
})
assert(compact=="family_room_flexible",
	"a frozen compact house must use its family's resolved extension")
assert(api.room_extension_material_template({template="unknown"})==nil)
print("room material-family recovery passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testDeadResidentJobRecovery()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(local saved = 0
local save_ok = true
local nodes = {}
local function key(pos)
	return pos.x .. ":" .. pos.y .. ":" .. pos.z
end
local core_stubs = {
	get_node_or_nil=function(pos) return nodes[key(pos)] or {name="air"} end,
	is_protected=function() return false end,
	log=function() end,
}
for k,v in pairs(core_stubs) do core[k]=v end
freeminer_villagers = {
	_copy=function(value)
		if type(value) ~= "table" then return value end
		local result = {}
		for k, child in pairs(value) do result[k] = freeminer_villagers._copy(child) end
		return result
	end,
	_position=function(value) return value end,
	_save=function() saved=saved+1;return save_ok end,
	is_safe_node_position=function() return true end,
	resident_inventory_pending_delivery_count=function() return 0 end,
	_build_cell_matches=function(expected,node) return expected.name==node.name end,
}
core.native_village_register_job_recovery_api(freeminer_villagers)
local gather_pos={x=1,y=2,z=3}
local placed_pos={x=4,y=2,z=3}
local retry_pos={x=7,y=2,z=3}
nodes[key(gather_pos)]={name="air"}
nodes[key(placed_pos)]={name="default:wood"}
nodes[key(retry_pos)]={name="air"}
local spent_gather={id=1,kind="gather",resident="dead",area_id="woodlot",
	harvest_phase="prepared",harvest_resident="dead",work_pos=gather_pos,
	expected={name="default:tree"}}
local completed_build={id=2,kind="build",resident="dead",build_item="default:wood",
	build_phase="prepared",before="default:wood",target=placed_pos,work_pos=placed_pos,
	stockpile={x=0,y=0,z=0},expected={name="default:wood"}}
local retry_build={id=3,kind="build",resident="dead",build_item="default:wood",
	build_phase="prepared",before="default:wood",target=retry_pos,work_pos=retry_pos,
	stockpile={x=0,y=0,z=0},expected={name="default:wood"}}
local village={id="v",stockpile={x=0,y=0,z=0},residents={},
	jobs={spent_gather,completed_build,retry_build}}
local ok,changed=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and changed and saved==1)
assert(spent_gather.dispersed and not spent_gather.resident and
	spent_gather.harvest_phase==nil,
	"a dead worker's changed prepared harvest must not retry the dig forever")
assert(completed_build.build_phase=="placed" and not completed_build.build_item and
	not completed_build.resident,
	"a placed build node should advance after its worker dies")
assert(retry_build.build_phase==nil and retry_build.build_item==nil and
	not retry_build.resident and retry_build.target.x==0,
	"an unplaced build should return to stock for a replacement worker")

local clearance={id=5,kind="gather",managed_adapter="stuck_path_cut",
	resident="worker",area_id="path_repair",work_pos=gather_pos,
	expected={name="default:dirt"}}
village.residents={worker={carried="",inventory={}}}
village.jobs={clearance}
local before_clearance_save=saved
ok,changed=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and not changed and saved==before_clearance_save and
	clearance.resident=="worker",
	"a stuck-path cut should stay with the resident whose stance was validated")
village.residents={}
ok,changed=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and changed and not clearance.resident,
	"a dead clearance owner must release its cut for a surviving resident")

local stale_build={id=9,kind="build",resident="worker",build_item="default:torch",
	build_phase="prepared",before="air",target={x=5,y=2,z=3},
	stock_target={x=0,y=0,z=0},work_pos={x=5,y=2,z=3},
	expected={name="default:torch"}}
village.residents={worker={carried="",inventory={}}}
village.jobs={stale_build}
ok,changed=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and changed and not stale_build.resident and not stale_build.build_item and
	stale_build.build_phase==nil and stale_build.target.x==0,
	"a prepared build with missing worker cargo must return to stock for a fresh claim")

local empty_delivery={id=6,kind="deliver",resident="worker",
	inventory_delivery=true,actor="village"}
village.residents={worker={carried="",inventory={}}}
village.jobs={empty_delivery}
ok,changed=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and changed and #village.jobs==0,
	"an unleased inventory delivery with no cargo must be retired")
local required_delivery={id=7,kind="deliver",resident="worker",
	inventory_delivery=true,actor="village"}
local dependent={id=8,kind="build",depends_on={7}}
village.jobs={required_delivery,dependent}
ok,changed=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(ok and not changed and #village.jobs==2 and village.jobs[1]==required_delivery,
	"an empty delivery that another job depends on must remain queued")
village.jobs={empty_delivery}
save_ok=false
local saved_delivery,delivery_error=
	freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(not saved_delivery and delivery_error=="could not save recovered job assignments" and
	#village.jobs==1 and village.jobs[1]==empty_delivery,
	"a failed stale-delivery cleanup save must restore its job")

local failed={id=4,kind="gather",resident="dead",area_id="woodlot",
	harvest_phase="prepared",harvest_resident="dead",work_pos=gather_pos,
	expected={name="default:tree"}}
village.jobs={failed}
save_ok=false
local rejected,reason=freeminer_villagers.recover_unleased_job_assignments(village,{})
assert(not rejected and reason=="could not save recovered job assignments" and
	failed.resident=="dead" and failed.harvest_phase=="prepared" and not failed.dispersed,
	"failed recovery saves must retain the previous job state")
print("dead resident job recovery checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testAutoForage()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(local time=100
local apple={x=2,y=0,z=0}
local village={stockpile_start=false,setup_actor="v",meeting={x=0,y=0,z=0},
	stockpile={x=0,y=0,z=0},resource_areas={},stock_targets={},jobs={}}
local protected=false
local path_batches, single_path_calls={},0
local core_stubs={registered_nodes={air={walkable=false},stone={walkable=true},
	["default:apple"]={on_dig=function() end}},registered_items={["default:apple"]={}},
	get_us_time=function() return time*1000000 end,
	native_village_scan_forage_nodes=function(_,cursor)
		return {apple},cursor%16+1
	end,
	native_village_forage_catalog=function(food_needed,food_nodes,resource_nodes,
			fallbacks,shortages,unmet)
		local foods,demand,fallback={}, {}, {}
		local function add(node,drop,is_fallback)
			if core.registered_nodes[node] and core.registered_items[drop] and not foods[node] then
				foods[node]=drop
				fallback[node]=is_fallback == true
			end
		end
		if food_needed then
			for _,entry in ipairs(food_nodes) do add(entry.node,entry.drop,false) end
			for node,drop in pairs(fallbacks) do add(node,drop,false) end
		end
		for _,entry in ipairs(resource_nodes) do
			for _,shortage in ipairs(shortages) do
				if (shortage.pending_transfers or 0)==0 and shortage.name==entry.drop and
					unmet and unmet(shortage)>0 then
					demand[entry.drop]=unmet(shortage)
					add(entry.node,entry.drop,entry.fallback)
				end
			end
		end
		local names={}
		for node in pairs(foods) do names[#names+1]=node end
		table.sort(names)
		return foods,names,demand,fallback
	end,
	get_node_or_nil=function(p)
		if p.x==apple.x and p.y==apple.y and p.z==apple.z then
			return {name="default:apple"}
		end
		local support_y=apple.y==0 and -1 or apple.y-2
		return {name=p.y==support_y and "stone" or "air"}
	end,
	is_protected=function() return protected end,
	native_village_store_set_village_fields=function(_,fields)
		for key,value in pairs(fields) do village[key]=value end
		return true
	end,
	native_village_store_jobs=function() return village.jobs end,
	native_village_store_job_fields=function(_,job_id)
		for _,job in ipairs(village.jobs) do if job.id==job_id then return job end end
	end,
	native_village_store_set_job_fields=function(_,job_id,fields)
		for _,job in ipairs(village.jobs) do
			if job.id==job_id then
				for key,value in pairs(fields) do job[key]=value end
				return true
			end
		end
		return false
	end,
	native_village_store_remove_job=function(_,job_id)
		for i,job in ipairs(village.jobs) do
			if job.id==job_id then table.remove(village.jobs,i); return true end
		end
		return false
	end,
	native_village_forage_reachable=function(site,pos)
		if freeminer_villagers.inside_village(site,pos) then return true end
		for _,anchor in ipairs({site.meeting,site.stockpile}) do
			if anchor and (pos.x-anchor.x)^2+(pos.z-anchor.z)^2<=48^2 and
				math.abs(pos.y-anchor.y)<=12 then return true end
		end
		return false
	end,
	native_village_forage_stands=function(pos,actor,site,stable,foods,expected)
		local result={}
		if foods then
			local node=core.get_node_or_nil(pos)
			local def=node and core.registered_nodes[node.name]
			if not node or (expected and foods[node.name]~=expected) or not def or
				type(def.on_dig)~="function" or
				not core.native_village_forage_reachable(site,pos) or
				core.is_protected(pos,actor) or core.is_protected(pos,"") then
				return result
			end
		end
		for _,dy in ipairs({0,-1}) do
			for _,d in ipairs({{1,0},{-1,0},{0,1},{0,-1}}) do
				local stand={x=pos.x+d[1],y=pos.y+dy,z=pos.z+d[2]}
				local feet=core.get_node_or_nil(stand)
				local floor_pos={x=stand.x,y=stand.y-1,z=stand.z}
				local floor=core.get_node_or_nil(floor_pos)
				local head=core.get_node_or_nil({x=stand.x,y=stand.y+1,z=stand.z})
				local def=floor and core.registered_nodes[floor.name]
				if feet and feet.name=="air" and head and head.name=="air" and
					def and def.walkable and stable(floor,def,floor_pos) and
					core.native_village_forage_reachable(site,stand) and
					not core.is_protected(stand,actor) and
					not core.is_protected(stand,"") then result[#result+1]=stand end
			end
		end
		return result
	end,
	native_village_forage_candidates=function(matches,actor,site,foods,stable)
		local candidates={}
		for i=1,math.min(#matches,64) do
			local pos=matches[i]
			local node=core.get_node_or_nil(pos)
			local drop=node and foods[node.name]
			local def=node and core.registered_nodes[node.name]
			if drop and def and type(def.on_dig)=="function" and
				core.native_village_forage_reachable(site,pos) and
				not core.is_protected(pos,actor) and not core.is_protected(pos,"") then
				for _,stand in ipairs(core.native_village_forage_stands(pos,actor,site,
					stable,foods)) do
					candidates[#candidates+1]={pos=pos,drop=drop,stand=stand}
				end
			end
		end
		return candidates
	end,
	native_village_forage_routes=function(origin,candidates,jump,drop)
		local targets={}
		for i,candidate in ipairs(candidates) do targets[i]=candidate.stand end
		if type(core.native_mob_has_ground_paths)=="function" then
			local ok,routes=pcall(core.native_mob_has_ground_paths,
				origin,targets,jump,drop,true)
			local valid=ok and type(routes)=="table" and #routes>0 and
				#routes<=#candidates and (#routes==#candidates or routes[#routes]==true)
			if valid then
				for i=1,#routes do if type(routes[i])~="boolean" then valid=false;break end end
			end
			if valid then return routes end
		end
		local routes={}
		for i,candidate in ipairs(candidates) do
			routes[i]=type(core.native_mob_has_ground_path)=="function" and
				core.native_mob_has_ground_path(origin,candidate.stand,jump,drop)==true or false
		end
		return routes
	end,
	native_village_forage_resolve=function(origin,candidates,jump,drop,commit)
		local routes=core.native_village_forage_routes(origin,candidates,jump,drop)
		local checked,reachable_count,nearest=0,0,nil
		for i,reachable in ipairs(routes) do
			checked=checked+1
			if reachable then
				reachable_count=reachable_count+1
				local stop,result=commit(candidates[i])
				if stop then return {stop=true,result=result,checked=checked,
					reachable=reachable_count} end
			elseif not nearest then nearest=candidates[i] end
		end
		return {stop=false,nearest_blocked=nearest,checked=checked,
			reachable=reachable_count}
	end,
	native_village_forage_plan=function(areas,current_targets,previous,pos,drop,actor,
			resource_only,residents,meal_value)
		local targets={}
		for key,value in pairs(current_targets) do targets[key]=value end
		local changed=false
		if not resource_only then
			residents=math.max(1,residents or 0)
			meal_value=math.max(1,meal_value or 1)
			local needed=math.floor((residents+1)*3/meal_value)+1
			local current=targets[drop]
			if type(current)~="table" then current={base=0,per_resident=0} end
			local base,per=current.base or 0,current.per_resident or 0
			if base+per*residents<needed then
				current.base=math.max(base,math.ceil(needed-per*residents))
				current.per_resident=per
				targets[drop]=current
				changed=true
			end
		end
		local covered=previous and pos.x>=previous.min.x and pos.x<=previous.max.x and
			pos.y>=previous.min.y and pos.y<=previous.max.y and
			pos.z>=previous.min.z and pos.z<=previous.max.z and
			(resource_only or targets[drop]~=nil) or false
		local planned={}
		for _,area in ipairs(areas) do if area.id~="auto_forage" then
			planned[#planned+1]=area end end
		if not covered then planned[#planned+1]={id="auto_forage",kind="wild_food",
			actor=actor,min={x=pos.x-2,y=pos.y-1,z=pos.z-2},
			max={x=pos.x+2,y=pos.y+2,z=pos.z+2}} end
		return {stock_targets=targets,stock_targets_changed=changed,covered=covered,
			resource_areas=planned}
	end,
	native_village_forage_gate=function(id,areas,jobs,get_lease,set_areas,limit)
		local previous
		for _,area in ipairs(areas) do
			if area.kind=="wild_food" and area.id~="idle_gather" then
				previous=area
				if area.id~="auto_forage" then return {action="manual",previous=area} end
				break
			end
		end
		if not previous and #areas>=limit then return {action="full"} end
		if previous then
			for _,job in ipairs(jobs) do
				if job.area_id==previous.id then
					local failures=job.route_failures or 0
					local lease=job.resident and get_lease and get_lease(id,job.resident)
					if failures<3 or lease and lease.id==job.id or job.harvest_phase or job.depends_on then
						return {action="blocked",previous=previous,job_id=job.id,failures=failures}
					end
					if job.kind~="gather" or not core.native_village_store_remove_job(id,job.id) then
						return {action="retire_failed",previous=previous}
					end
					local replacement={}
					for _,area in ipairs(areas) do
						if area.id~=previous.id then replacement[#replacement+1]=area end
					end
					if set_areas(id,replacement) then
						return {action="retired",previous=previous,job_id=job.id}
					end
					return {action="retire_failed",previous=previous}
				end
			end
		end
		return {action="scan",previous=previous}
	end,
	native_mob_has_ground_path=function()
		single_path_calls=single_path_calls+1
		return true
	end,
	native_mob_has_ground_paths=function(from,targets,_,_,stop_after_first)
		assert(stop_after_first==true)
		local copy_targets={}
		for i,target in ipairs(targets) do copy_targets[i]={x=target.x,y=target.y,z=target.z} end
		path_batches[#path_batches+1]=copy_targets
		return {false,true}
	end}
for k,v in pairs(core_stubs) do core[k]=v end
freeminer_villagers={_meal_values={},_load=function() return village end,
	_save=function() return true end,
	_copy=function(t) local r={};for k,v in pairs(t) do r[k]=v end;return r end,
	get_food_reserve=function() return {reliable=true,meals=0,residents=3} end,
	inside_village=function() return true end,
	get_resident_job=function() return nil end,
	is_stable_build_support=function(_,def) return def and def.walkable end,
	find_standing=function(p) return p end,
	set_stock_targets=function(_,t) village.stock_targets=t;return true end,
	set_resource_areas=function(_,a) village.resource_areas=a;return true end}
core.native_village_register_auto_forage_api(freeminer_villagers)
core.native_village_register_auto_forage_planner_api(freeminer_villagers)
protected=true
assert(not freeminer_villagers.plan_auto_forage("v") and #village.resource_areas==0)
protected=false;time=161
assert(freeminer_villagers.plan_auto_forage("v"))
assert(#path_batches==1 and #path_batches[1]>=2 and single_path_calls==0,
	"forage route candidates were not checked in one ordered batch")
assert(path_batches[1][1].x==3 and path_batches[1][2].x==1,
	"forage batching changed cardinal candidate order")
assert(village.resource_areas[1].kind=="wild_food" and village.stock_targets["default:apple"].base==13)
assert(not freeminer_villagers.plan_auto_forage("v"))
village.resource_areas={}; village.stock_targets={}
core.native_mob_has_ground_paths=nil
time=222
assert(freeminer_villagers.plan_auto_forage("v") and single_path_calls>0,
	"missing batch API did not fall back to ordered single-target checks")
time=283
assert(not freeminer_villagers.plan_auto_forage("v"))
assert(#village.resource_areas==1 and village.resource_areas[1].min.x==0)
village.resource_areas={}; village.stock_targets={}
freeminer_villagers.inside_village=function(_,p) return p.x<=0 end
time=344
assert(freeminer_villagers.plan_auto_forage("v"),
	"nearby food just outside the original village boundary was ignored")
assert(village.resource_areas[1].max.x>=4,
	"forage area did not authorize the reachable outside food source")
village.resource_areas={{id="manual",kind="wild_food"}}
time=405
assert(not freeminer_villagers.plan_auto_forage("v") and village.resource_areas[1].id=="manual")
village.resource_areas={}
for i=1,8 do
	village.resource_areas[i]={id="area_"..i,kind="wood",actor="v",
		min={x=i,y=0,z=0},max={x=i,y=0,z=0}}
end
time=466
assert(freeminer_villagers.plan_auto_forage("v"),
	"the former eight-area cap blocked emergency wild-food discovery")
assert(#village.resource_areas==9 and village.resource_areas[9].kind=="wild_food",
	"foraging did not add its bounded area after the village used eight areas")
village.resource_areas={{id="auto_forage",kind="wild_food",actor="v",
	min={x=0,y=-1,z=0},max={x=4,y=2,z=4}}}
village.jobs={{id=77,kind="gather",area_id="auto_forage",planned=true,
	resident="worker",work_pos=apple,target={x=3,y=0,z=0}}}
assert(freeminer_villagers.note_auto_forage_failure("v",77,3))
time=527
assert(freeminer_villagers.plan_auto_forage("v"),
	"three failed forage routes should retire the stale site and resurvey")
assert(#village.jobs==0 and village.resource_areas[1].id=="auto_forage" and
	village.resource_areas[1].min.x==0,
	"stale forage retirement must preserve a replacement reachable site")
village.resource_areas={}; village.stock_targets={}; village.jobs={}
village.jobs={{id=78,kind="gather",area_id="auto_forage",route_failures=2}}
assert(freeminer_villagers.mark_auto_forage_job("v",78) and
		village.jobs[1].route_failures==0,
	"committed forage work should clear its stale route failures")
village.jobs={}
core.native_mob_has_ground_paths=function(_,targets)
	local routes={}
	for i=1,#targets do routes[i]=false end
	return routes
end
time=588
assert(freeminer_villagers.plan_auto_forage("v"),
	"safe unreachable food should be registered to give path repair a target")
assert(village.resource_areas[1].id=="auto_forage" and
	village.resource_areas[1].min.x==0,
	"route-blocked forage discovery did not register a bounded source")
village.resource_areas={}; village.stock_targets={}; village.jobs={}
apple.y=2; time=649
assert(freeminer_villagers.plan_auto_forage("v"),
	"edible nodes above ground should be reachable from a supported lower stance")
assert(village.resource_areas[1].min.y==1,
	"the forage site did not include its supported lower standing position")
print("automatic wild-food discovery checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testWheatSeedDependency()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(-- Run from the repository root with lua.
local core_stubs = {
	get_modpath=function() return "mods/freeminer/freeminer_villagers" end,
	register_chatcommand=function() end,
}
for k,v in pairs(core_stubs) do core[k]=v end
local function copy(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, item in pairs(value) do result[key] = copy(item) end
	return result
end

local village = {next_job=1,jobs={},stockpile={x=10,y=1,z=0},
	residents={farmer={role="farmer",carried=""}}}
local handlers = {}
local function append_job(record, job)
	if #record.jobs >= 512 then return nil, "job limit reached" end
	job.id=record.next_job
	record.next_job=record.next_job+1
	record.jobs[#record.jobs+1]=job
	return job.id
end
core.native_village_store_append_job_unique=function(_,job)
	for _,existing in ipairs(village.jobs) do
		if existing.kind==job.kind and existing.work_pos and job.work_pos and
				existing.work_pos.x==job.work_pos.x and
				existing.work_pos.y==job.work_pos.y and
				existing.work_pos.z==job.work_pos.z then
			return nil,"already queued"
		end
	end
	return append_job(village,job)
end
local api = {
	_copy=copy,
	_load=function() return village end,
	_save=function() return true end,
	_position=function(pos) return type(pos)=="table" and copy(pos) or nil end,
	valid_id=function(value) return type(value)=="string" end,
	find_standing=function(pos) return copy(pos) end,
	find_stockpile_standing=function(pos) return copy(pos) end,
	register_job_handler=function(kind, handler) handlers[kind]=handler end,
	append_job=append_job,
	append_job_saved=function(record, job)
		local id, err=append_job(record,job)
		if not id then return nil,err end
		return id
	end,
	inspect_default_wheat_plant_site=function()
		return {actor="village",soil_param2=3}
	end,
}
core.native_village_register_resident_transfer_queues=function(received_api)
	received_api.queue_tool_pickup=function() return 1 end
	received_api.queue_wheat_seed_pickup=function(village_id,resident_id,actor,parent_id)
		local resident=village.residents[resident_id]
		if not resident then return nil,"unknown resident" end
		if resident.transfer or (resident.carried and resident.carried~="") then
			return nil,"resident carrying or reconciling another item"
		end
	for _,job in ipairs(village.jobs) do
			if job.kind=="fetch_wheat_seed" and job.resident==resident_id then
				return nil,"seed pickup already queued"
			end
		end
		local job={kind="fetch_wheat_seed",target=copy(village.stockpile),
			stock_target=copy(village.stockpile),priority=100,role=resident.role,
			resident=resident_id,actor=actor,reach=1.9}
		local id,err=append_job(village,job)
		if not id then return nil,err end
		if parent_id then
			for _,parent in ipairs(village.jobs) do
				if parent.id==parent_id then
					parent.depends_on=parent.depends_on or {}
					parent.depends_on[#parent.depends_on+1]=id
					break
				end
			end
		end
		return id
	end
end
core.native_mob_register_job_dependencies_api=function(received_api)
	received_api.job_dependencies_satisfied=function(job)
		return not job.depends_on or #job.depends_on==0
	end
	received_api.resolve_completed_prerequisite=function(record,completed_id)
		for _,job in ipairs(record.jobs) do
			local index=1
			while job.depends_on and index<=#job.depends_on do
				if job.depends_on[index]==completed_id then
					table.remove(job.depends_on,index)
				else
					index=index+1
				end
			end
		end
	end
end
freeminer_villagers = api
local pos=function(value) return copy(value) end
local same_pos=function(a,b)
	return a.x==b.x and a.y==b.y and a.z==b.z
end

core.native_village_register_resident_transfer_queues(api)
core.native_village_register_wheat_planting_api(api, {
	load=api._load, save=api._save, copy=copy, expire=function() return {} end,
	position=pos, same_position=same_pos, MAX_JOBS=512})
core.native_mob_register_job_dependencies_api(freeminer_villagers)

local plant_id=assert(api.queue_wheat_plant("village","field",
	{x=0,y=0,z=0},{x=1,y=1,z=0},true,"farmer"))
local fetch_id=assert(api.queue_wheat_seed_pickup("village","farmer",
	"village",plant_id))
local plant, fetch=village.jobs[1],village.jobs[2]
assert(plant.id==plant_id and plant.kind=="plant_wheat" and
	plant.resident=="farmer" and plant.depends_on[1]==fetch_id)
assert(fetch.id==fetch_id and fetch.kind=="fetch_wheat_seed" and
	fetch.resident=="farmer")
assert(not api.job_dependencies_satisfied(plant),
	"planting must wait for the linked seed pickup")

api.resolve_completed_prerequisite(village,fetch_id)
assert(api.job_dependencies_satisfied(plant),
	"verified seed pickup should make its planting continuation ready")
assert(api.queue_wheat_seed_pickup("village","farmer","village",plant_id)==nil,
	"a resident must not receive duplicate seed-fetch work")

print("wheat planting seed dependency checks passed")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testPlayerDelivery()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(
local function copy(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, entry in pairs(value) do result[key] = copy(entry) end
	return result
end

local function new_stack(value)
	local name, count = "", 0
	if type(value) == "table" then
		name = value._name or ""
		count = value._count or 0
	else
		local text = tostring(value or "")
		local parsed_name, parsed_count = text:match("^(%S+)%s*(%d+)$")
		if parsed_name then
			name, count = parsed_name, tonumber(parsed_count)
		else
			local only = text:match("^(%S+)$")
			if only then name, count = only, 1 end
		end
	end
	local self = {_stack=true, _name=name, _count=count}
	function self:get_name() return self._name end
	function self:get_count() return self._count end
	function self:set_count(n)
		self._count = math.floor(tonumber(n) or 0)
		if self._count <= 0 then self._count = 0; self._name = "" end
	end
	function self:is_empty() return self._count <= 0 or self._name == "" end
	function self:to_string()
		if self:is_empty() then return "" end
		return self._name .. " " .. tostring(self._count)
	end
	function self:take_item(n)
		n = math.min(self._count, math.floor(tonumber(n) or 0))
		self._count = self._count - n
		if self._count <= 0 then self._count = 0; self._name = "" end
	end
	function self:add_item(other)
		if other == nil or other:is_empty() then return ItemStack("") end
		if self:is_empty() then
			self._name = other:get_name()
			self._count = other:get_count()
		elseif self._name == other:get_name() then
			self._count = self._count + other:get_count()
		else
			return ItemStack(other:to_string())
		end
		return ItemStack("")
	end
	function self:item_fits(other)
		return self:is_empty() or
			(other ~= nil and self._name == other:get_name())
	end
	function self:equals(other)
		return other ~= nil and self._name == other:get_name() and
			self._count == other:get_count()
	end
	return self
end
ItemStack = new_stack

local function new_inventory(size)
	local inv = {slots = {}, size = size}
	for index = 1, size do inv.slots[index] = "" end
	function inv:get_size(list) return self.size end
	function inv:get_stack(list, index)
		return ItemStack(self.slots[index] or "")
	end
	function inv:set_stack(list, index, stack)
		self.slots[index] = stack and stack:to_string() or ""
	end
	function inv:stack_at(index) return self.slots[index] or "" end
	return inv
end

local function new_player(name, inventory)
	local player = {inventory = inventory, name = name, pos = {x=1, y=2, z=4}}
	function player:is_player() return true end
	function player:get_player_name() return self.name end
	function player:get_inventory() return self.inventory end
	function player:get_wield_index() return 1 end
	function player:get_wielded_item()
		return self.inventory:get_stack("main", 1)
	end
	function player:get_pos() return self.pos end
	return player
end

local village_store, stock_inv, player_inv
local save_ok, verify_result, stockpile_visible

local function reset_village(request)
	village_store = {v = {
		id = "v",
		stockpile = {x=1, y=2, z=3},
		operations = {},
		request = request,
	}}
	save_ok = true
	verify_result = true
	stockpile_visible = true
	stock_inv = new_inventory(32)
	player_inv = new_inventory(4)
end

local function make_request(overrides)
	local request = {item="default:stone", quantity=2, contributed=0,
		version=7, actor="village", reward=""}
	for key, value in pairs(overrides or {}) do request[key] = value end
	return request
end

local function make_session(guid, offer, version)
	local actual_guid = guid or "guid1"
	return {
		village = "v",
		guid = actual_guid,
		offer = offer or 5,
		request_version = version or 7,
		object = {
			get_guid = function() return actual_guid end,
			get_pos = function() return {x=1, y=2, z=4} end,
		},
	}
end

core.native_village_store_fields = function(id, fields)
	local source = village_store[id]
	if not source then return nil end
	local view = {}
	for _, name in ipairs(fields) do view[name] = copy(source[name]) end
	return view
end
core.native_village_store_set_village_fields = function(id, fields)
	if not save_ok then return false end
	local source = village_store[id]
	if not source then return false end
	for key, value in pairs(fields) do source[key] = copy(value) end
	return true
end
core.get_node_or_nil = function(pos)
	if stockpile_visible and pos and pos.x == 1 and pos.y == 2 and pos.z == 3 then
		return {name="freeminer_villagers:stockpile"}
	end
	return nil
end
core.get_meta = function(pos)
	return {
		get_string = function(_, key)
			if key == "village_id" then return village_store.v.id end
			return ""
		end,
		get_inventory = function() return stock_inv end,
	}
end

local api = {}
freeminer_villagers = api
api._copy = copy
api.near = function(first, second, radius)
	return math.abs(first.x - second.x) <= radius and
		math.abs(first.y - second.y) <= radius and
		math.abs(first.z - second.z) <= radius
end
api.get_stockpile = function()
	local slots = {}
	for index = 1, 32 do slots[index] = stock_inv.slots[index] end
	return slots
end
api.get_stockpile_slot_locks = function() return {} end
api._verify_operation = function() return verify_result end
core.native_village_register_delivery_api(api)

-- Basic contribution moves one item into the stockpile and out of the player.
reset_village(make_request())
stock_inv:set_stack("main", 1, ItemStack("default:gravel 10"))
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
local player = new_player("alice", player_inv)
local ok, msg = api.complete_player_delivery(make_session(), player)
assert(ok == true and msg == "Thank you for helping the village",
	tostring(ok) .. ":" .. tostring(msg))
assert(stock_inv:stack_at(1) == "default:gravel 10")
assert(stock_inv:stack_at(2) == "default:stone 1", stock_inv:stack_at(2))
assert(player_inv:stack_at(1) == "default:stone 2", player_inv:stack_at(1))
assert(village_store.v.request.contributed == 1)
local operation = village_store.v.operations["v:5:7"]
assert(operation and operation.phase == "committed" and operation.finishing == false)
local dup_ok, dup_msg = api.complete_player_delivery(make_session(), player)
assert(dup_ok == nil and dup_msg == "already committed",
	tostring(dup_ok) .. ":" .. tostring(dup_msg))

-- Finishing delivery consumes the promised reward from stockpile and gives it.
reset_village(make_request({quantity=2, contributed=1, reward="default:bread 1"}))
stock_inv:set_stack("main", 1, ItemStack("default:bread 2"))
player_inv:set_stack("main", 1, ItemStack("default:stone 1"))
player = new_player("alice", player_inv)
ok, msg = api.complete_player_delivery(make_session(), player)
assert(ok == true and msg == "Delivery complete", tostring(ok) .. ":" .. tostring(msg))
assert(village_store.v.request.contributed == 2 and
	village_store.v.request.rewarded_to == "alice")
assert(stock_inv:stack_at(1) == "default:bread 1",
	"s1="..stock_inv:stack_at(1).." s2="..stock_inv:stack_at(2)..
	" p1="..player_inv:stack_at(1).." msg="..tostring(msg))
assert(stock_inv:stack_at(2) == "default:stone 1", stock_inv:stack_at(2))
assert(player_inv:stack_at(1) == "default:bread 1", player_inv:stack_at(1))

-- Missing reward leaves both inventories untouched.
reset_village(make_request({quantity=2, contributed=1, reward="default:bread 1"}))
stock_inv:set_stack("main", 1, ItemStack("default:gravel 1"))
player_inv:set_stack("main", 1, ItemStack("default:stone 1"))
player = new_player("alice", player_inv)
ok, msg = api.complete_player_delivery(make_session(), player)
assert(ok == nil and msg == "The promised reward is sold out; your item was not taken",
	tostring(ok) .. ":" .. tostring(msg))
assert(stock_inv:stack_at(1) == "default:gravel 1" and
	stock_inv:stack_at(2) == "" and player_inv:stack_at(1) == "default:stone 1")
assert(village_store.v.request.contributed == 1)

-- The exact requested item must be held.
reset_village(make_request())
player_inv:set_stack("main", 1, ItemStack("default:dirt 1"))
player = new_player("alice", player_inv)
ok, msg = api.complete_player_delivery(make_session(), player)
assert(ok == nil and msg == "Hold the exact requested item",
	tostring(ok) .. ":" .. tostring(msg))

local function prepared_operation()
	return {
		kind = "player_delivery",
		phase = "prepared",
		player = "alice",
		player_size = 4,
		player_changes = {[1] = {before="default:stone 3", after="default:stone 2"}},
		stock_changes = {[2] = {before="", after="default:stone 1"}},
		request_version = 7,
		request_before = 0,
		request_after = 1,
		finishing = false,
	}
end

-- Prepared operations are replayed safely from their slot snapshots.
reset_village(make_request())
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
stock_inv:set_stack("main", 1, ItemStack("default:gravel 10"))
village_store.v.operations["v:5:7"] = prepared_operation()
player = new_player("alice", player_inv)
local recovered, result = api.reconcile_player_deliveries("v", player)
assert(recovered == true and result == "recovered",
	tostring(recovered) .. ":" .. tostring(result))
assert(player_inv:stack_at(1) == "default:stone 2", player_inv:stack_at(1))
assert(stock_inv:stack_at(2) == "default:stone 1", stock_inv:stack_at(2))
assert(village_store.v.request.contributed == 1)
assert(village_store.v.operations["v:5:7"].phase == "committed")

-- Completion after a crash recovers the previous delivery first.
reset_village(make_request({quantity=2}))
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
village_store.v.operations["v:5:7"] = prepared_operation()
player = new_player("alice", player_inv)
ok, msg = api.complete_player_delivery(make_session(), player)
assert(ok == true and
	msg == "Your previous delivery was recovered; open a new offer",
	tostring(ok) .. ":" .. tostring(msg))
assert(village_store.v.request.contributed == 1)

-- Changed stock conflicts are rejected before any inventory is touched.
reset_village(make_request())
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
stock_inv:set_stack("main", 2, ItemStack("default:gravel 4"))
local conflict = prepared_operation()
conflict.stock_changes[2] = {before="default:gravel 5", after="default:stone 1"}
village_store.v.operations["v:5:7"] = conflict
player = new_player("alice", player_inv)
recovered, result = api.reconcile_player_deliveries("v", player)
assert(recovered == false and result ==
	"a saved player delivery conflicts with changed inventory; contact an administrator",
	tostring(recovered) .. ":" .. tostring(result))
assert(player_inv:stack_at(1) == "default:stone 3" and
	stock_inv:stack_at(2) == "default:gravel 4")
assert(village_store.v.operations["v:5:7"].phase == "prepared")

-- A changed request version blocks recovery.
reset_village(make_request({version=8}))
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
village_store.v.operations["v:5:7"] = prepared_operation()
player = new_player("alice", player_inv)
recovered, result = api.reconcile_player_deliveries("v", player)
assert(recovered == false and result ==
	"delivery request changed; contact an administrator",
	tostring(recovered) .. ":" .. tostring(result))

-- A missing stockpile blocks recovery without applying player changes.
reset_village(make_request())
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
village_store.v.operations["v:5:7"] = prepared_operation()
stockpile_visible = false
player = new_player("alice", player_inv)
recovered, result = api.reconcile_player_deliveries("v", player)
assert(recovered == false and result ==
	"village stockpile is unavailable for delivery recovery",
	tostring(recovered) .. ":" .. tostring(result))
assert(player_inv:stack_at(1) == "default:stone 3")

-- A failed intent save verifies storage and refuses to take items.
reset_village(make_request())
save_ok = false
verify_result = false
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
player = new_player("alice", player_inv)
ok, msg = api.complete_player_delivery(make_session(), player)
assert(ok == nil and msg == "Could not save delivery intent; nothing was changed",
	tostring(ok) .. ":" .. tostring(msg))
assert(player_inv:stack_at(1) == "default:stone 3" and
	stock_inv:stack_at(2) == "")
assert(village_store.v.operations["v:5:7"] == nil)

-- A failed recovery save reports that the delivery was applied.
reset_village(make_request())
save_ok = false
player_inv:set_stack("main", 1, ItemStack("default:stone 3"))
village_store.v.operations["v:5:7"] = prepared_operation()
player = new_player("alice", player_inv)
recovered, result = api.reconcile_player_deliveries("v", player)
assert(recovered == false and result ==
	"delivery was applied but its recovery record could not be saved",
	tostring(recovered) .. ":" .. tostring(result))
assert(player_inv:stack_at(1) == "default:stone 2" and
	stock_inv:stack_at(2) == "default:stone 1")
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testStockpileRetarget()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(freeminer_villagers = freeminer_villagers or {}
core = core or {}
core.is_protected = function() return false end
core.register_node = function() end
local api = freeminer_villagers
local stockpile = {x=0,y=10,z=0}
local village = {stockpile=stockpile,jobs={},residents={worker={carried=""}}}
local old = {x=1,y=10,z=0}
local too_far = {x=4,y=10,z=0}
local alternative = {x=1,y=10,z=1}
local job = {id=1,kind="deliver",target=old,actor="worker"}
village.jobs[1] = job

local radius, retargeted
api._load = function() return village end
api.has_job_lease = function() return true end
api._copy = function(pos) return {x=pos.x,y=pos.y,z=pos.z} end
api._save = function() return true end
api.near = function(a,b,epsilon)
	return math.abs(a.x-b.x)<=epsilon and math.abs(a.y-b.y)<=epsilon and
		math.abs(a.z-b.z)<=epsilon
end
api.find_reachable_standing = function(_, work, _, _, _, accept, _, _, search_radius)
	assert(work == stockpile)
	radius = search_radius
	assert(not accept(too_far), "stockpile recovery accepted an out-of-reach stance")
	assert(accept(alternative))
	return alternative
end
api.line_to_node_clear = function() return true end
api.retarget_work = function(_, target)
	retargeted = target
	return true
end

core=core or {}
core.native_village_store_job_field=function(_, job_id, field)
	for _,job in pairs(village.jobs or {}) do
		if job.id==job_id then return job[field] end
	end
	return nil
end
core.native_village_store_resident_carry=function(_, rid)
	local resident=village.residents and village.residents[rid]
	return {stack=resident and resident.carried or ""}
end
core.native_village_store_field=function(id, field)
	if field=="id" then return village.id or id end
	return village[field]
end
core.native_village_store_set_job_fields=function(_, job_id, fields)
	for _,job in pairs(village.jobs or {}) do
		if job.id==job_id then
			for k,v in pairs(fields) do job[k]=v end
			return true
		end
	end
	return false
end
core.native_village_register_stockpile_api(api)
assert(api.stockpile_target_in_range(stockpile, {x=-1,y=10,z=2}),
	"the existing diagonal stockpile stance must stay within player-like interaction reach")
assert(not api.stockpile_target_in_range(stockpile, too_far))
local travel = {job=job,village="probe",resident="worker",token="lease",
	stockpile_close_approach=true}
assert(api.refresh_stock_standing(travel,{get_pos=function() return {x=2,y=10,z=0} end}))
assert(not travel.stockpile_close_approach, "a new stance should permit a close approach")
assert(radius == 8, "stockpile recovery should search beyond adjacent cells")
assert(retargeted == alternative)
assert(job.target.x == alternative.x)
job.kind, job.target = "build", old
village.residents.worker.carried = ""
assert(api.refresh_stock_standing(travel,{get_pos=function() return {x=2,y=10,z=0} end}),
	"empty handed builder should retarget its stockpile pickup trip")
assert(job.target.x == alternative.x)
village.residents.worker.carried = "default:stone"
local before_build = retargeted
assert(not api.refresh_stock_standing(travel,{get_pos=function() return {x=2,y=10,z=0} end}),
	"builder carrying material must keep its target at the construction site")
assert(retargeted == before_build)
village.residents.worker.carried = ""
job.kind, job.target = "path_repair_fill", old
assert(api.refresh_stock_standing(travel,{get_pos=function() return {x=2,y=10,z=0} end}),
	"empty handed path repair worker should retarget its stockpile trip")
village.residents.worker.carried = "default:dirt"
local before = retargeted
assert(not api.refresh_stock_standing(travel,{get_pos=function() return {x=2,y=10,z=0} end}),
	"loaded path repair worker must keep its target at the hole")
assert(retargeted == before)
return true
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}


	void testStockpileReservations()
	{
		MockServer server(getTestTempDirectory());
		const auto filename = getTestTempFile();
		{
			std::ofstream out(filename);
			out << R"FMSCRIPT(
local inventory = {"default:gravel 10", "default:stone 20", "default:wood 5"}
local stock_ok = true
local leases = {}

core.native_village_store_get_stockpile = function(id, actor)
	if not stock_ok then return nil, "stockpile unavailable" end
	local stacks = {}
	for index = 1, 32 do stacks[index] = inventory[index] or "" end
	return stacks, nil
end
core.native_village_store_stock_pending_slots = function()
	return {}, {}, {}
end
core.native_village_store_job_field = function()
	return nil
end

local api = {}
freeminer_villagers = api
api.has_job_lease = function(village, resident, job, token)
	return leases[village .. ":" .. resident .. ":" .. job .. ":" .. token] == true
end
api._copy = function(value)
	if type(value) ~= "table" then return value end
	local result = {}
	for key, entry in pairs(value) do result[key] = api._copy(entry) end
	return result
end

core.register_node = function() end
core.register_craft = function() end
core.native_village_register_stockpile_api(api)

local stacks, stock_error = api.get_stockpile("v", "alice")
assert(type(stacks) == "table" and stacks[1] == "default:gravel 10" and
	stacks[2] == "default:stone 20", tostring(stacks))
stock_ok = false
local missing, missing_error = api.get_stockpile("v", "alice")
assert(missing == nil and missing_error == "stockpile unavailable",
	tostring(missing) .. ":" .. tostring(missing_error))
stock_ok = true

assert(api.stockpile_target_in_range({x=0, y=10, z=0}, {x=-1, y=10, z=2}))
assert(not api.stockpile_target_in_range({x=0, y=10, z=0}, {x=4, y=10, z=0}))
assert(api.unmet_stock_count({unmet=3, shortage=5}) == 3)
assert(api.unmet_stock_count({shortage=5, locked=2, carried=1}) == 2)
assert(api.unmet_stock_count({shortage=5, reserved=2, carried=1}) == 2)

local ok, err = api.reserve_stockpile("v", "r", 7, "tok", "alice", {["default:stone"]=15})
assert(ok == false and err == "lease not held", tostring(ok) .. ":" .. tostring(err))
leases["v:r:7:tok"] = true
ok, err = api.reserve_stockpile("v", "r", 7, "tok", "alice", {["default:stone"]=15})
assert(ok == true, tostring(ok) .. ":" .. tostring(err))
ok, err = api.reserve_stockpile("v", "r", 7, "tok", "alice", {["default:stone"]=15})
assert(ok == false and err == "job already reserved", tostring(ok) .. ":" .. tostring(err))

local reservation, reservation_error =
	api.get_stockpile_reservation("v", "r", 7, "tok", "alice")
assert(reservation and reservation[2] and reservation[2].name == "default:stone" and
	reservation[2].count == 15 and reservation[2].stack == "default:stone 20",
	tostring(reservation and reservation[2] and reservation[2].stack))

local locks = api.get_stockpile_slot_locks("v", "alice")
assert(locks and locks[2] == true and not locks[3])
local slot, stack = api.find_unreserved_stockpile_slot("v", "alice", "default:wood")
assert(slot == 3 and stack == "default:wood 5", tostring(slot) .. ":" .. tostring(stack))
local blocked_slot, blocked_error =
	api.find_unreserved_stockpile_slot("v", "alice", "default:stone")
assert(blocked_slot == nil and blocked_error == "no unreserved item",
	tostring(blocked_slot) .. ":" .. tostring(blocked_error))

leases["v:r:8:tok"] = true
ok, err = api.reserve_stockpile("v", "r", 8, "tok", "alice", {["default:wood"]=6})
assert(ok == false and err == "insufficient unreserved stock",
	tostring(ok) .. ":" .. tostring(err))
local _, empty_error = api.reserve_stockpile("v", "r", 8, "tok", "alice", {})
assert(empty_error == "invalid request", tostring(empty_error))
local _, bad_name_error =
	api.reserve_stockpile("v", "r", 8, "tok", "alice", {["bad"]=1})
assert(bad_name_error == "invalid request", tostring(bad_name_error))
local _, bad_count_error =
	api.reserve_stockpile("v", "r", 8, "tok", "alice", {["default:wood"]=0})
assert(bad_count_error == "invalid request", tostring(bad_count_error))

local release_ok, release_error = api.release_stockpile("v", "r", 7, "bad")
assert(release_ok == false and release_error == "lease not held",
	tostring(release_ok) .. ":" .. tostring(release_error))
release_ok, release_error = api.release_stockpile("v", "r", 7, "tok")
assert(release_ok == true, tostring(release_ok) .. ":" .. tostring(release_error))
local released, released_error =
	api.get_stockpile_reservation("v", "r", 7, "tok", "alice")
assert(released == nil and released_error == "reservation not held",
	tostring(released) .. ":" .. tostring(released_error))
)FMSCRIPT";
		}
		server.createScripting();
		auto *script = server.getScriptIface();
		try {
			script->loadBuiltin();
			script->loadMod(filename, BUILTIN_MOD_NAME);
		} catch (const ModError &e) {
			std::cerr << "Lua script error: " << e.what() << std::endl;
			UASSERT(false);
		}
	}

};

static TestFmVillageScript g_test_instance;
