/*
Copyright (C) 2026 proler <proler@gmail.com>
*/

/*
This file is part of Freeminer.

Freeminer is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Freeminer  is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Freeminer.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "fm_earth_far_osm.h"

#include <filesystem>
#include <set>

#include "fm_earth_far_osm_build.h"
#include "fm_earth_far_osm_cache.h"
#include "fm_earth_far_osm_index.h"
#include "emerge.h"
#include "serverenvironment.h"

#if USE_OSMIUM

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <chrono>
#include <condition_variable>
#include <iterator>
#include <map>
#include <thread>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "constants.h"
#include "fm_far_database.h"
#include "log.h"
#include "map.h"
#include "mapblock.h"
#include "mapgen/earth/arnis-cpp/src/block_definitions.h"
#include "mapgen/earth/arnis_block.h"
#include "mapgen/earth/osmium-inl.h"
#include "profiler.h"
#include "server.h"
#include "servermap.h"
#include "settings.h"
#include "util/numeric.h"

namespace arnis
{
void init(MapgenEarth *mg);
}

namespace earth_far_osm
{
namespace
{
using Cells = std::array<Cell, block_volume>;

// The same projection as MapgenEarth::pos_to_ll / ll_to_pos for flat worlds, in
// double precision so that distant far blocks keep their exact coordinates.
constexpr double metres_per_degree = EQUATOR_LEN / 360.0;

double toLongitude(const MapgenEarth &mg, double x)
{
	return x * mg.scale.X / metres_per_degree + mg.center.X;
}

double toLatitude(const MapgenEarth &mg, double z)
{
	return z * mg.scale.Z / metres_per_degree + mg.center.Z;
}

// Terrain surface for a cell sample, in nodes. NaN marks a position without
// elevation data.
double groundAt(const MapgenEarth &mg, std::int64_t x, std::int64_t z, block_step_t step)
{
	auto *holder = MapgenEarth::maps_holder.get();
	if (!holder || !mg.mg_params)
		return std::numeric_limits<double>::quiet_NaN();
	const double lat = toLatitude(mg, static_cast<double>(z));
	const double lon = toLongitude(mg, static_cast<double>(x));
	if (!(lat > -90.0 && lat < 90.0 && lon > -180.0 && lon < 180.0))
		return std::numeric_limits<double>::quiet_NaN();
	const auto height = holder->hgt_reader.get(static_cast<float>(lat),
			static_cast<float>(lon), step, mg.mg_params->world_elevation_step);
	const double ground = std::ceil(height / mg.scale.Y) - mg.center.Y;
	return std::isfinite(ground) ? ground : std::numeric_limits<double>::quiet_NaN();
}

bool enabled()
{
	bool value = true;
	g_settings->getBoolNoEx("earth_far_osm", value);
	return value;
}

// The defaults follow the distance at which the far mesh uses a step: step 8 is
// used from about 130 km, step 9 from about 260 km. Large areas stay meaningful
// there, small details do not.
block_step_t buildingsStep()
{
	s16 value = 12;
	g_settings->getS16NoEx("earth_far_osm_buildings", value);
	return static_cast<block_step_t>(rangelim(value, s16(1), s16(cache_step_max)));
}

// Highest far mesh step up to which an OSM feature is still drawn into far
// blocks. Zero disables the feature. The step is capped at the highest step the
// cache distinguishes, so the cache never has to be rebuilt for a higher setting.
block_step_t featureStep(const char *name, s16 default_step)
{
	s16 value = default_step;
	g_settings->getS16NoEx(name, value);
	return static_cast<block_step_t>(rangelim(value, s16(0), s16(cache_step_max)));
}

bool roadsAtStep(block_step_t step)
{
	return featureStep("earth_far_osm_roads", 12) >= step;
}

bool lightsAtStep(block_step_t step)
{
	return featureStep("earth_far_osm_lights", 11) >= step;
}

bool airportsAtStep(block_step_t step)
{
	return featureStep("earth_far_osm_airports", 13) >= step;
}

bool waterAtStep(block_step_t step)
{
	return featureStep("earth_far_osm_water", 15) >= step;
}

bool landCoverAtStep(block_step_t step)
{
	return featureStep("earth_far_osm_landcover", 15) >= step;
}

// A block is only generated when at least one feature is still drawn at its step.
bool anyFeatureAtStep(block_step_t step)
{
	return buildingsStep() >= step || roadsAtStep(step) || lightsAtStep(step) ||
		   airportsAtStep(step) || waterAtStep(step) || landCoverAtStep(step);
}

// Nodes of the far block land cover, resolved by the names of the running game.
content_t landContent(const NodeDefManager &ndef, Cell kind)
{
	const auto usable = [&](content_t id) {
		if (id == CONTENT_IGNORE || id == CONTENT_AIR || id == CONTENT_UNKNOWN ||
				id >= ndef.size())
			return false;
		const auto &feature = ndef.get(id);
		return storableNodeName(feature.name) && !feature.isLiquid();
	};
	const auto first = [&](std::initializer_list<const char *> names) {
		for (const auto *name : names) {
			const auto id = ndef.getId(name);
			if (usable(id))
				return id;
		}
		return static_cast<content_t>(CONTENT_IGNORE);
	};
	// Every kind falls back to a plainer ground of the same colour family.
	switch (kind) {
	case Cell::Forest:
		return first({"default:leaves", "mcl_core:leaves", "default:pine_needles",
				"mcl_core:spruceleaves", "default:dirt_with_grass",
				"mcl_core:dirt_with_grass"});
	case Cell::Field:
		return first({"default:dirt_with_dry_grass", "mcl_core:dirt_with_dry_grass",
				"default:dry_dirt_with_dry_grass", "default:dirt_with_grass",
				"mcl_core:dirt_with_grass"});
	case Cell::Grass:
		return first({"default:dirt_with_grass", "mcl_core:dirt_with_grass",
				"default:dirt", "mcl_core:dirt"});
	case Cell::Sand:
		return first({"default:sand", "mcl_core:sand", "default:desert_sand",
				"mcl_core:desert_sand", "mapgen_sand"});
	case Cell::Rock:
		return first({"default:stone", "mcl_core:stone", "default:cobble",
				"mcl_core:cobble", "mapgen_stone"});
	case Cell::Ice:
		return first({"default:ice", "mcl_core:ice", "mcl_core:packed_ice",
				"mcl_core:blue_ice", "mapgen_ice"});
	case Cell::Snow:
		return first({"mcl_core:snowblock", "default:snowblock", "default:snow",
				"mcl_core:snow", "mapgen_snow", "default:ice", "mcl_core:ice",
				"mapgen_ice"});
	case Cell::Urban:
		return first({"default:stonebrick", "mcl_core:stonebrick", "default:cobble",
				"mcl_core:cobble", "default:stone", "mcl_core:stone", "mapgen_stone"});
	case Cell::Bare:
		return first({"default:dirt", "mcl_core:dirt", "default:coarse_dirt",
				"mcl_core:coarse_dirt", "mapgen_dirt", "mapgen_stone"});
	default:
		return CONTENT_IGNORE;
	}
}

// The client draws the terrain surface in the cell above the ground when its far
// mesh underground depth is not negative.
bool surfaceRoundUp()
{
	return g_settings->getS16("farmesh_surface_depth") >= 0;
}

double minCells()
{
	float value = 0.5f;
	g_settings->getFloatNoEx("earth_far_osm_min_cells", value);
	return std::max(0.0f, value);
}

// The cache rules of the running settings. Any change makes the far OSM cache
// stale, because feature buckets are capped by these limits.
CacheInfo currentCacheInfo()
{
	CacheInfo info;
	info.version = cache_version;
	info.min_cells = minCells();
	info.buildings = static_cast<std::uint8_t>(buildingsStep());
	info.roads = static_cast<std::uint8_t>(featureStep("earth_far_osm_roads", 12));
	info.lights = static_cast<std::uint8_t>(featureStep("earth_far_osm_lights", 11));
	info.airports = static_cast<std::uint8_t>(featureStep("earth_far_osm_airports", 13));
	info.water = static_cast<std::uint8_t>(featureStep("earth_far_osm_water", 15));
	info.landcover =
			static_cast<std::uint8_t>(featureStep("earth_far_osm_landcover", 15));
	info.max_step = std::max({info.buildings, info.roads, info.lights, info.airports,
			info.water, info.landcover});
	if (info.max_step == 0)
		info.max_step = 1;
	return info;
}

Projection toProjection(const MapgenEarth &mg)
{
	return Projection{mg.center.X, mg.center.Z, mg.center.Y, mg.scale.X, mg.scale.Z,
			mg.scale.Y, EQUATOR_LEN / 360.0};
}

double heightScale(const MapgenEarth &mg)
{
	return heightScale(toProjection(mg));
}

struct Key
{
	bpos_t x{}, y{}, z{};
	block_step_t step{};
	// clang-format off
	auto operator<=>(const Key &) const = default;
	// clang-format on
};

struct TileKey
{
	int lat{}, lon{};
	std::uint8_t level{};
	// clang-format off
	auto operator<=>(const TileKey &) const = default;
	// clang-format on
};

struct Job
{
	MapgenEarth *mg{};
	Key key{};
	// Retain already loaded dependencies across retries, even when a block
	// touches more geographic tiles than the shared LRU can hold at once.
	std::map<TileKey, std::shared_ptr<const IndexedTile>> tiles;
	std::optional<TerrainSamples> terrain;
	CacheInfo cache_info{};
	std::chrono::steady_clock::time_point deferred_at{};
};

struct TileJob
{
	TileKey key;
	const MapgenEarth *mg;
	CacheInfo info;
};
} // namespace

class Generator
{
public:
	explicit Generator(Server &server) : m_server(server)
	{
		s16 threads = 4;
		g_settings->getS16NoEx("earth_far_osm_threads", threads);
		try {
			for (int i = 0; i < std::clamp<int>(threads, 1, 16); ++i)
				m_workers.emplace_back([this] { drain(); });
			// Cache preparation can involve a download and several PBF passes. Keep
			// it off the voxel workers so already available tiles can continue.
			for (int i = 0; i < 2; ++i)
				m_cache_workers.emplace_back([this] { drainTiles(); });
		} catch (...) {
			stop();
			throw;
		}
	}

	~Generator() { stop(); }

	RequestResult request(MapgenEarth *mg, const Key &key, bool stale)
	{
		const std::lock_guard lock(m_mutex);
		if (m_stopping)
			return RequestResult::Disabled;
		const auto wanted = currentCacheInfo();
		if (!sameCacheInfo(m_cache_info, wanted)) {
			m_cache_info = wanted;
			m_empty_blocks.clear();
			m_deferred.clear();
		}
		if (m_empty_blocks.contains(key))
			return RequestResult::Empty;
		if (m_queued.contains(key))
			return RequestResult::Pending;
		// Backpressure leaves the request at the server for a prompt retry.
		// Never discard an already accepted block merely because another arrived.
		if (m_queued.size() >= queued_blocks_limit)
			return RequestResult::Pending;
		const auto now = Clock::now();
		if (now >= m_next_deferred_cleanup) {
			std::erase_if(m_deferred, [&](const auto &entry) {
				return now - entry.second.deferred_at > std::chrono::seconds(15);
			});
			m_next_deferred_cleanup = now + std::chrono::seconds(1);
		}
		m_queued.emplace(key);
		if (auto deferred = m_deferred.extract(key); !deferred.empty())
			m_queue[stale][key.step].push_back(std::move(deferred.mapped()));
		else
			m_queue[stale][key.step].push_back(Job{mg, key, {}, {}, wanted});
		++m_queue_size;
		m_work_cv.notify_one();
		return RequestResult::Pending;
	}

private:
	void stop()
	{
		{
			const std::lock_guard lock(m_mutex);
			m_stopping = true;
		}
		m_work_cv.notify_all();
		m_tile_cv.notify_all();
		m_workers.clear();
		m_cache_workers.clear();
	}

	void drain()
	{
		for (;;) {
			Job job;
			{
				std::unique_lock lock(m_mutex);
				m_work_cv.wait(lock, [&] { return m_stopping || m_queue_size != 0; });
				if (m_stopping)
					return;
				// Visit LODs from the closest (smallest step) to the farthest.
				// Rotate after each job so distant surface coverage keeps progressing.
				bool stale = (++m_priority_turn % 4 == 0);
				const auto available = [&](bool priority) {
					return std::any_of(m_queue[priority].begin(), m_queue[priority].end(),
							[](const auto &queue) { return !queue.empty(); });
				};
				if (!available(stale))
					stale = !stale;
				while (m_queue[stale][m_next_step[stale]].empty())
					advanceStep(m_next_step[stale]);
				auto &queue = m_queue[stale][m_next_step[stale]];
				job = std::move(queue.front());
				queue.pop_front();
				--m_queue_size;
				advanceStep(m_next_step[stale]);
			}
			bool waiting = false;
			try {
				waiting = process(job);
			} catch (const std::exception &error) {
				warningstream << "Earth far OSM: " << error.what() << "\n";
			}
			const std::lock_guard lock(m_mutex);
			m_queued.erase(job.key);
			if (waiting) {
				job.deferred_at = Clock::now();
				if (m_deferred.size() >= queued_blocks_limit)
					m_deferred.erase(m_deferred.begin());
				m_deferred.insert_or_assign(job.key, std::move(job));
			}
		}
	}

	static void advanceStep(block_step_t &step)
	{
		step = step + 1 < FARMESH_STEP_MAX ? step + 1 : 1;
	}

	bool process(Job &job)
	{
		if (m_server.asyncTasksStopping() || !enabled() ||
				!anyFeatureAtStep(job.key.step))
			return false;
		auto *mg = job.mg;
		const v3bpos_t bpos{job.key.x, job.key.y, job.key.z};
		if (!m_server.isFarBlockRequested(bpos, job.key.step)) {
			g_profiler->add("Server: Earth far OSM stale", 1);
			return false;
		}
		std::vector<FarLight> lights;
		auto cells = build(job, bpos, job.key.step, lights);
		if (!cells)
			return true;
		limitLights(lights);
		if (!hasContent(*cells) && lights.empty()) {
			rememberEmpty(job.key, job.cache_info);
			return false;
		}
		std::array<std::uint8_t, block_volume> night_light{};
		if (lightsAtStep(job.key.step)) {
			const auto cell = std::int64_t{1} << job.key.step;
			const auto origin_x = std::int64_t(bpos.X) * MAP_BLOCKSIZE;
			const auto origin_y = std::int64_t(bpos.Y) * MAP_BLOCKSIZE;
			const auto origin_z = std::int64_t(bpos.Z) * MAP_BLOCKSIZE;
			const auto scale = std::abs(mg->scale.X);
			const auto horizontal_metre = scale > 0.0 ? 1.0 / scale : 1.0;
			collectLightPools(
					lights, origin_x, origin_y, origin_z, cell, horizontal_metre,
					1.0 / heightScale(*mg), surfaceRoundUp(),
					[&](std::int64_t x, std::int64_t z) {
						return groundAt(*mg, x, z, job.key.step);
					},
					night_light);
		}
		if (!m_server.asyncTasksStopping() &&
				save(m_server, *mg, bpos, job.key.step, *cells, lights, night_light))
			g_profiler->add("Server: Earth far OSM blocks", 1);
		return false;
	}

	static bool hasContent(const Cells &cells)
	{
		return std::find_if(cells.begin(), cells.end(), [](const Cell cell) {
			return cell == Cell::Building || cell == Cell::Road || cell == Cell::Water ||
				   isLandCell(cell);
		}) != cells.end();
	}

	void rememberEmpty(const Key &key, const CacheInfo &info)
	{
		// Blocks without buildings are not stored. Remember them for this server
		// session so that the periodic requests of the client do not parse the
		// same OSM tile again and again.
		const std::lock_guard lock(m_mutex);
		if (!sameCacheInfo(info, m_cache_info))
			return;
		if (m_empty_blocks.size() >= empty_blocks_limit)
			m_empty_blocks.erase(m_empty_blocks.begin());
		m_empty_blocks.emplace(key);
	}

	// Voxelizes one far block. Returns nothing while the OSM data is unavailable,
	// so that a later request can retry it.
	std::optional<Cells> build(Job &job, const v3bpos_t &bpos, block_step_t step,
			std::vector<FarLight> &lights)
	{
		const auto &mg = *job.mg;
		const auto wanted = currentCacheInfo();
		if (!sameCacheInfo(job.cache_info, wanted)) {
			job.cache_info = wanted;
			job.tiles.clear();
		}
		const std::int64_t cell = std::int64_t{1} << step;
		const std::int64_t origin_x = std::int64_t(bpos.X) * MAP_BLOCKSIZE;
		const std::int64_t origin_y = std::int64_t(bpos.Y) * MAP_BLOCKSIZE;
		const std::int64_t origin_z = std::int64_t(bpos.Z) * MAP_BLOCKSIZE;
		const std::int64_t side = MAP_BLOCKSIZE * cell;
		// Sample exactly the same columns that will be voxelized, including peaks
		// and valleys missed by the old nine-point estimate. Reuse these samples
		// throughout the rasterization passes.
		if (!job.terrain) {
			bool missing = false;
			job.terrain = sampleTerrain(
					origin_x, origin_z, cell, [&](std::int64_t x, std::int64_t z) {
						const auto height = groundAt(mg, x, z, step);
						const auto lat = toLatitude(mg, z);
						const auto lon = toLongitude(mg, x);
						if (!std::isfinite(height) && lat > -90.0 && lat < 90.0 &&
								lon > -180.0 && lon < 180.0)
							missing = true;
						return height;
					});
			if (missing) {
				job.terrain.reset();
				return std::nullopt;
			}
		}
		const auto &[heights, lowest, highest] = *job.terrain;
		const auto ground = [&](std::int64_t x, std::int64_t z) {
			const auto dx = x - origin_x;
			const auto dz = z - origin_z;
			if (dx >= 0 && dx < side && dz >= 0 && dz < side && dx % cell == 0 &&
					dz % cell == 0)
				return heights[columnIndex(dx / cell, dz / cell)];
			return groundAt(mg, x, z, step);
		};
		Cells cells;
		cells.fill(Cell::Air);
		if (lowest > highest)
			return cells;

		const auto tallest =
				static_cast<double>(MapgenEarth::MAX_BUILDING_HEIGHT) / heightScale(mg);
		if (origin_y - cell > highest + tallest + 1.0 / heightScale(mg) ||
				origin_y + side <= lowest - cell)
			return cells;

		auto tiles = loadTiles(job, origin_x, origin_z, side, step);
		if (!tiles)
			return std::nullopt;

		fillTerrain(origin_x, origin_y, origin_z, cell, ground, cells);

		const auto horizontal_scale = std::abs(mg.scale.X);
		const auto horizontal_metre =
				horizontal_scale > 0.0 ? 1.0 / horizontal_scale : 1.0;
		const auto min_rank = minRoadRank(step);
		const auto round_up = surfaceRoundUp();
		const bool buildings = buildingsStep() >= step;
		const bool roads = roadsAtStep(step);
		const bool airports = airportsAtStep(step);
		const bool water = waterAtStep(step);
		const bool land_cover = landCoverAtStep(step);
		const bool lights_on = lightsAtStep(step);
		const FeatureBounds bounds{double(origin_x), double(origin_z),
				double(origin_x + side), double(origin_z + side)};
		// Roads can reach a block from outside their centreline bounds.
		const FeatureBounds road_bounds{bounds.min_x - cell / 2.0,
				bounds.min_z - cell / 2.0, bounds.max_x + cell / 2.0,
				bounds.max_z + cell / 2.0};
		for (const auto &indexed : *tiles) {
			const auto &tile = indexed->tile;
			const auto footprints =
					buildings || lights_on
							? indexed->footprints.select(tile.footprints, bounds)
							: std::vector<Footprint>{};
			const auto lines = roads || airports || water || lights_on
									   ? indexed->roads.select(tile.roads, road_bounds)
									   : std::vector<Road>{};
			if (buildings)
				voxelizeFootprints(footprints, tile.points, origin_x, origin_y, origin_z,
						cell, minCells(), ground, cells);
			if (roads)
				voxelizeRoads(lines, tile.points, origin_x, origin_y, origin_z, cell,
						min_rank, round_up, ground, cells, Line::Road);
			if (airports) {
				voxelizeRoads(lines, tile.points, origin_x, origin_y, origin_z, cell,
						min_rank, round_up, ground, cells, Line::Strip);
				voxelizeAreas(indexed->paved_areas.select(tile.paved_areas, bounds),
						tile.points, origin_x, origin_y, origin_z, cell, minCells(),
						round_up, ground, cells, Cell::Road);
			}
			if (water) {
				voxelizeRoads(lines, tile.points, origin_x, origin_y, origin_z, cell,
						min_rank, round_up, ground, cells, Line::Water);
				voxelizeAreas(indexed->water_areas.select(tile.water_areas, bounds),
						tile.points, origin_x, origin_y, origin_z, cell, minCells(),
						round_up, ground, cells, Cell::Water);
			}
			if (land_cover)
				voxelizeLand(indexed->land_areas.select(tile.land_areas, bounds),
						tile.points, origin_x, origin_y, origin_z, cell, minCells(),
						round_up, ground, cells);
			if (lights_on)
				collectLights(footprints, lines,
						indexed->lamps.select(tile.lamps, bounds), tile.points, origin_x,
						origin_z, cell, minCells(), min_rank, step, horizontal_metre,
						1.0 / heightScale(mg), ground, lights);
		}
		// A light belongs to the block that contains its height. Without this,
		// a block above or below the terrain could be saved as air plus lights,
		// hide the client mapgen fallback, and leave a hole in the far surface.
		std::erase_if(lights, [&](const FarLight &light) {
			return light.y < origin_y || light.y >= origin_y + side;
		});
		return cells;
	}

	// Cache directory name of a 1 degree tile, independent of the source file
	// name. The source may be a 1 degree grid file or a 10 degree fallback extract.
	static std::string cacheDirName(double lat0, double lon0)
	{
		const int lat = static_cast<int>(std::floor(lat0));
		const int lon = static_cast<int>(std::floor(lon0));
		char buff[64];
		std::snprintf(buff, sizeof(buff), "%c%02d%c%03d-far", lat >= 0 ? 'N' : 'S',
				std::abs(lat), lon > 0 ? 'W' : 'E', std::abs(lon));
		return buff;
	}

	// Cache files for one geographic tile are built by only one loader at a time.
	// Valid derived files are usable even when the source extract is unavailable.
	bool deriveLevels(const std::filesystem::path &dir, std::uint8_t from,
			std::uint8_t to, const std::string &name, const Projection &projection)
	{
		for (std::uint8_t level = from; level <= to; ++level) {
			const auto path = dir / cacheStepFileName(level);
			std::filesystem::remove(path);
			CacheStats stats;
			std::string error;
			if (!deriveFarOsmCacheLevel(
						dir.string(), level, projection, &stats, &error)) {
				actionstream << "Earth far OSM: cache level " << static_cast<int>(level)
							 << " failed for " << name << ": " << error << "\n";
				return false;
			}
		}
		return true;
	}

	std::filesystem::path ensureTileCache(
			const MapgenEarth &mg, const TileKey &key, const CacheInfo &wanted)
	{
		const auto root =
				std::filesystem::path(MapgenEarth::maps_holder->data_root) / "far_osm";
		const auto name = cacheDirName(key.lat, key.lon);
		const auto dir = root / name;
		const auto base = dir / cacheStepFileName(1);
		const auto projection = toProjection(mg);
		const auto info = std::filesystem::exists(base) ? readCacheInfo(base.string())
														: std::nullopt;
		if (info && sameCacheInfo(*info, wanted)) {
			std::uint8_t level = 2;
			while (level <= key.level &&
					std::filesystem::exists(dir / cacheStepFileName(level)))
				++level;
			if (level <= key.level &&
					!deriveLevels(dir, level, key.level, name, projection))
				return {};
			return dir;
		}

		const auto grid = earth_osmium_detail::gridFile(key.lat + 0.5, key.lon + 0.5);
		if (grid.empty() || !std::filesystem::exists(grid)) {
			warningstream << "Earth far OSM: OSM grid file not available for " << name
						  << "\n";
			return {};
		}
		const auto temporary = root / (name + ".tmp");
		std::error_code error_code;
		std::filesystem::create_directories(root, error_code);
		std::filesystem::remove_all(temporary, error_code);
		CacheStats stats;
		std::string error;
		if (!buildFarOsmCache(grid, projection, key.lat, key.lon, wanted,
					temporary.string(), &stats, &error)) {
			std::filesystem::remove_all(temporary, error_code);
			actionstream << "Earth far OSM: cache build failed for " << name << ": "
						 << error << "\n";
			return {};
		}
		// Publish the base independently: a failure deriving a coarse level must
		// leave the expensive successful extraction available for the next retry.
		std::filesystem::remove_all(dir, error_code);
		std::filesystem::rename(temporary, dir, error_code);
		if (error_code) {
			std::filesystem::remove_all(temporary, error_code);
			return {};
		}
		if (!deriveLevels(dir, 2, key.level, name, projection))
			return {};
		const auto base_name = std::filesystem::path(grid).stem().string();
		std::filesystem::remove_all(root / (base_name + "-far"), error_code);
		actionstream << "Earth far OSM: cache " << name << " built in " << stats.seconds
					 << " s: " << stats.features << " features, " << stats.bytes
					 << " bytes, level " << static_cast<int>(key.level) << "\n";
		return dir;
	}

	std::shared_ptr<const IndexedTile> prepareTile(const TileJob &job)
	{
		const auto dir = ensureTileCache(*job.mg, job.key, job.info);
		if (dir.empty())
			return {};
		const auto path = dir / cacheStepFileName(job.key.level);
		Tile tile;
		if (!readFarOsmCache(path.string(), toProjection(*job.mg), tile)) {
			// A failed parse is not an empty tile. Force regeneration and retry
			// instead of persisting an incomplete block or caching it as empty.
			actionstream << "Earth far OSM: damaged cache file " << path.string() << "\n";
			std::filesystem::remove(path);
			return {};
		}
		return std::make_shared<const IndexedTile>(std::move(tile));
	}

	void drainTiles()
	{
		for (;;) {
			TileJob job;
			Clock::time_point failed_until;
			{
				std::unique_lock lock(m_mutex);
				const auto available = [&] {
					return std::find_if(m_tile_queue.begin(), m_tile_queue.end(),
							[&](const auto &candidate) {
								return !m_active_tiles.contains(
										{candidate.key.lat, candidate.key.lon});
							});
				};
				m_tile_cv.wait(lock,
						[&] { return m_stopping || available() != m_tile_queue.end(); });
				if (m_stopping)
					return;
				auto it = available();
				// Prefer the finest requested cache level. For the same level,
				// retain request order. Periodically take the oldest eligible tile
				// so a moving player cannot starve the rest of the surface.
				if (++m_tile_priority_turn % 4 != 0) {
					for (auto candidate = std::next(it); candidate != m_tile_queue.end();
							++candidate) {
						if (candidate->key.level < it->key.level &&
								!m_active_tiles.contains(
										{candidate->key.lat, candidate->key.lon}))
							it = candidate;
					}
				}
				job = *it;
				m_tile_queue.erase(it);
				const auto geo = std::make_pair(job.key.lat, job.key.lon);
				m_active_tiles.insert(geo);
				if (const auto failed = m_tile_failures.find(geo);
						failed != m_tile_failures.end())
					failed_until = failed->second;
			}
			std::shared_ptr<const IndexedTile> tile;
			try {
				if (!m_server.asyncTasksStopping() && Clock::now() >= failed_until)
					tile = prepareTile(job);
			} catch (const std::exception &error) {
				warningstream << "Earth far OSM: " << error.what() << "\n";
			}
			{
				const std::lock_guard lock(m_mutex);
				auto &entry = m_tiles.at(job.key);
				entry.tile = std::move(tile);
				entry.info = job.info;
				entry.queued = false;
				entry.used = ++m_clock;
				entry.loaded_at = Clock::now();
				const auto geo = std::make_pair(job.key.lat, job.key.lon);
				if (!entry.tile) {
					entry.retry_after =
							failed_until > entry.loaded_at
									? failed_until
									: entry.loaded_at + std::chrono::seconds(30);
					m_tile_failures.insert_or_assign(geo, entry.retry_after);
				} else {
					m_tile_failures.erase(geo);
				}
				m_active_tiles.erase(geo);
			}
			m_tile_cv.notify_all();
		}
	}

	std::shared_ptr<const IndexedTile> requestTile(
			const MapgenEarth &mg, const TileKey &key, const CacheInfo &wanted)
	{
		const std::lock_guard lock(m_mutex);
		if (m_stopping)
			return {};
		auto it = m_tiles.find(key);
		if (it == m_tiles.end()) {
			if (m_tiles.size() >= tile_cache_limit) {
				auto oldest = m_tiles.end();
				const auto cutoff = Clock::now() - std::chrono::seconds(2);
				for (auto candidate = m_tiles.begin(); candidate != m_tiles.end();
						++candidate) {
					const auto &entry = candidate->second;
					// Give a freshly loaded tile time to be claimed by the waiting
					// jobs before cold requests for other tiles can evict it.
					if (!entry.queued &&
							(!entry.tile || entry.tile.use_count() > 1 ||
									entry.loaded_at < cutoff) &&
							(oldest == m_tiles.end() || entry.used < oldest->second.used))
						oldest = candidate;
				}
				if (oldest == m_tiles.end())
					return {};
				m_tiles.erase(oldest);
			}
			it = m_tiles.try_emplace(key).first;
		}
		auto &entry = it->second;
		entry.used = ++m_clock;
		if (entry.tile && sameCacheInfo(entry.info, wanted))
			return entry.tile;
		if (!entry.queued && !sameCacheInfo(entry.info, wanted)) {
			entry.tile.reset();
			entry.retry_after = {};
		}
		const auto failed = m_tile_failures.find({key.lat, key.lon});
		if (!entry.queued && Clock::now() >= entry.retry_after &&
				(failed == m_tile_failures.end() || Clock::now() >= failed->second)) {
			entry.queued = true;
			m_tile_queue.push_back({key, &mg, wanted});
			m_tile_cv.notify_all();
		}
		return {};
	}

	// Enqueue every tile touched by a block, including those after a missing
	// tile. A block is published only once all required feature data is present.
	std::optional<std::vector<std::shared_ptr<const IndexedTile>>> loadTiles(Job &job,
			std::int64_t origin_x, std::int64_t origin_z, std::int64_t side,
			block_step_t step)
	{
		const auto &mg = *job.mg;
		std::vector<std::shared_ptr<const IndexedTile>> result;
		const auto lat_a = toLatitude(mg, static_cast<double>(origin_z));
		const auto lat_b = toLatitude(mg, static_cast<double>(origin_z + side));
		const auto lon_a = toLongitude(mg, static_cast<double>(origin_x));
		const auto lon_b = toLongitude(mg, static_cast<double>(origin_x + side));
		const auto lat_min = std::max(-90.0, std::min(lat_a, lat_b));
		const auto lat_max = std::min(90.0, std::max(lat_a, lat_b));
		const auto lon_min = std::max(-180.0, std::min(lon_a, lon_b));
		const auto lon_max = std::min(180.0, std::max(lon_a, lon_b));
		const auto required = static_cast<std::uint8_t>(std::clamp<block_step_t>(
				step, block_step_t{1}, block_step_t{cache_step_max}));
		// The block is half-open in world coordinates. With a reversed horizontal
		// scale its upper geographic edge (rather than the lower one) is inclusive.
		const int lat_end =
				std::min(90, static_cast<int>(lat_a > lat_b ? std::floor(lat_max) + 1
															: std::ceil(lat_max)));
		const int lon_end =
				std::min(180, static_cast<int>(lon_a > lon_b ? std::floor(lon_max) + 1
															 : std::ceil(lon_max)));
		bool complete = true;
		for (int lat = std::floor(lat_min); lat < lat_end; ++lat) {
			for (int lon = std::floor(lon_min); lon < lon_end; ++lon) {
				const TileKey key{lat, lon, required};
				auto found = job.tiles.find(key);
				if (found == job.tiles.end()) {
					if (auto tile = requestTile(mg, key, job.cache_info))
						found = job.tiles.emplace(key, std::move(tile)).first;
				}
				if (found != job.tiles.end())
					result.push_back(found->second);
				else
					complete = false;
			}
		}
		if (!complete)
			return std::nullopt;
		return result;
	}

	// Returns the first candidate that is a registered solid node, so a missing
	// mapping can never put an unregistered node id into a far block.
	static content_t firstUsable(
			const NodeDefManager *ndef, std::initializer_list<content_t> candidates)
	{
		for (const content_t candidate : candidates) {
			if (candidate == CONTENT_IGNORE || candidate == CONTENT_AIR ||
					candidate == CONTENT_UNKNOWN || candidate >= ndef->size())
				continue;
			const auto &feature = ndef->get(candidate);
			if (!storableNodeName(feature.name) || feature.isLiquid())
				continue;
			return candidate;
		}
		return CONTENT_IGNORE;
	}

	content_t roadContent(MapgenEarth &mg)
	{
		const auto *ndef = mg.m_emerge ? mg.m_emerge->ndef : nullptr;
		if (!ndef)
			return CONTENT_IGNORE;
		std::call_once(m_arnis_initialized, [&] { arnis::init(&mg); });
		// Arnis blocks are MapNodes: read their content, never cast the object.
		return firstUsable(
				ndef, {arnis::block_definitions::ROAD_ASPHALT.getContent(),
							  arnis::block_definitions::GRAY_CONCRETE.getContent(),
							  mg.n_stone.getContent()});
	}

	content_t buildingContent(MapgenEarth &mg)
	{
		const auto *ndef = mg.m_emerge ? mg.m_emerge->ndef : nullptr;
		if (!ndef)
			return CONTENT_IGNORE;
		std::call_once(m_arnis_initialized, [&] { arnis::init(&mg); });
		return firstUsable(
				ndef, {arnis::block_definitions::STONE_BRICKS.getContent(),
							  arnis::block_definitions::WHITE_CONCRETE.getContent(),
							  mg.n_stone.getContent()});
	}

	bool save(Server &server, MapgenEarth &mg, const v3bpos_t &bpos, block_step_t step,
			const Cells &cells, const std::vector<FarLight> &lights,
			const std::array<std::uint8_t, block_volume> &night_light)
	{
		const auto building = buildingContent(mg);
		if (building == CONTENT_IGNORE)
			return false;
		const auto road = roadContent(mg);
		auto &map = server.getEnv().getServerMap();
		auto *dbase = GetFarDatabase({}, server.far_dbases, map.m_savedir, step);
		if (!dbase)
			return false;
		const MapNode unknown(CONTENT_IGNORE);
		constexpr std::size_t land_kind_count = static_cast<std::size_t>(Cell::Snow) -
												static_cast<std::size_t>(Cell::Urban) + 1;
		std::array<content_t, land_kind_count> land{};
		for (int kind = static_cast<int>(Cell::Urban);
				kind <= static_cast<int>(Cell::Snow); ++kind) {
			const auto content = landContent(*mg.m_emerge->ndef, static_cast<Cell>(kind));
			// A kind without a registered node stays with the climate terrain.
			land[kind - static_cast<int>(Cell::Urban)] =
					content == CONTENT_IGNORE ? CONTENT_IGNORE : content;
		}
		const auto land_node = [&](Cell kind, u8 light) {
			const auto content =
					land[static_cast<int>(kind) - static_cast<int>(Cell::Urban)];
			return content == CONTENT_IGNORE ? unknown : MapNode(content, light);
		};
		auto block = map.createBlankBlockNoInsert(bpos);
		for (int z = 0; z < block_cells; ++z) {
			for (int y = 0; y < block_cells; ++y) {
				for (int x = 0; x < block_cells; ++x) {
					const auto cell = cells[cellIndex(x, y, z)];
					const auto index = cellIndex(x, y, z);
					const auto lit = night_light[index];
					// A solid surface next to a lit air cell borrows its light, so
					// roads, terrain and walls near a lamp render bright themselves.
					const std::uint8_t near = nearbyNightLight(night_light, x, y, z);
					// Keep terrain fallback cells intact; only actual air may carry
					// free-space lighting. Solid features borrow adjacent light.
					const auto light = static_cast<u8>(LIGHT_SUN | (lit << 4));
					const auto solid_light = static_cast<u8>(LIGHT_SUN | (near << 4));
					block->getNodeNoLock(v3pos_t(x, y, z)) =
							cell == Cell::Building	? MapNode(building, solid_light)
							: cell == Cell::Surface ? MapNode(CONTENT_IGNORE, solid_light)
							: cell == Cell::Stone
									? MapNode(mg.n_stone.getContent(), solid_light)
							: cell == Cell::Road ? MapNode(road, solid_light)
							: cell == Cell::Water
									? MapNode(mg.n_water.getContent(), solid_light)
							: isLandCell(cell) ? land_node(cell, solid_light)
											   : MapNode(CONTENT_AIR, light);
				}
			}
		}
		// An old timestamp keeps later merges of real blocks authoritative.
		block->setTimestampNoChangedFlag(0);
		block->far_step = step;
		block->setGenerated(true);
		block->m_light_points = std::make_shared<MapBlock::light_points_t>();
		for (const auto &light : lights) {
			block->m_light_points->try_emplace(
					v3pos_t(static_cast<pos_t>(light.x), static_cast<pos_t>(light.y),
							static_cast<pos_t>(light.z)),
					MapBlock::makeLightPoint(
							light.level, video::SColor(255, 255, 225, 170)));
		}

		const auto compression =
				rangelim(g_settings->getS16("map_compression_level_disk"), -1, 9);
		const auto write_lock = farmesh::lockFarBlockWrite(bpos, step);
		if (auto existing = loadBlockNoStore(&map, dbase, bpos)) {
			server.QueueFarBlockReady(existing, step);
			return true;
		}
		if (!ServerMap::saveBlock(block.get(), dbase, compression))
			return false;
		server.QueueFarBlockReady(block, step);
		return true;
	}

	using Clock = std::chrono::steady_clock;
	struct CachedTile
	{
		std::shared_ptr<const IndexedTile> tile;
		CacheInfo info{};
		Clock::time_point retry_after{}, loaded_at{};
		std::uint64_t used{};
		bool queued{};
	};

	static constexpr std::size_t tile_cache_limit = 128;
	static constexpr std::size_t empty_blocks_limit = 1 << 16;
	static constexpr std::size_t queued_blocks_limit = 8192;

	Server &m_server;
	std::mutex m_mutex;
	std::condition_variable m_work_cv, m_tile_cv;
	bool m_stopping{};
	std::array<std::array<std::deque<Job>, FARMESH_STEP_MAX>, 2> m_queue;
	std::size_t m_queue_size{};
	std::array<block_step_t, 2> m_next_step{1, 1};
	unsigned m_priority_turn{}, m_tile_priority_turn{};
	std::set<Key> m_queued;
	std::set<Key> m_empty_blocks;
	std::map<Key, Job> m_deferred;
	Clock::time_point m_next_deferred_cleanup{};
	std::deque<TileJob> m_tile_queue;
	std::set<std::pair<int, int>> m_active_tiles;
	std::map<std::pair<int, int>, Clock::time_point> m_tile_failures;
	std::map<TileKey, CachedTile> m_tiles;
	std::uint64_t m_clock{};
	CacheInfo m_cache_info{};
	std::once_flag m_arnis_initialized;
	std::vector<std::jthread> m_workers, m_cache_workers;
};

RequestResult requestBlock(MapgenEarth *mg, Server *server, const v3bpos_t &bpos,
		block_step_t step, bool stale)
{
	if (!enabled() || !mg || !server || mg->projection.curved || step < 1 ||
			step >= FARMESH_STEP_MAX || !anyFeatureAtStep(step))
		return RequestResult::Disabled;
	const std::lock_guard lock(server->far_osm_mutex);
	if (server->asyncTasksStopping())
		return RequestResult::Disabled;
	if (!server->far_osm_generator)
		server->far_osm_generator = std::make_shared<Generator>(*server);
	return server->far_osm_generator->request(
			mg, Key{bpos.X, bpos.Y, bpos.Z, step}, stale);
}

void stop(Server *server)
{
	std::shared_ptr<Generator> generator;
	{
		const std::lock_guard lock(server->far_osm_mutex);
		generator = std::move(server->far_osm_generator);
	}
	generator.reset();
}
} // namespace earth_far_osm

#endif
