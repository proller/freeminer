// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "mapgen/mapgen.h"
#include "mapgen/mg_biome.h"
#include "emerge.h"
#include "serverenvironment.h"

#include <algorithm>
#include <optional>

bool Mapgen::visible_water_level(const v3pos_t &p)
{
	return p.Y <= water_level;
}

MapNode Mapgen::visible_surface_by_climate(
		weather::heat_t heat, weather::humidity_t humidity) const
{
	if (heat < -10)
		return humidity < 25 ? visible_surface_permafrost : visible_surface_cold;
	if (heat < 0)
		return humidity < 35 ? visible_surface_tundra : visible_surface_cold;
	if (heat < 8)
		return humidity < 25 ? visible_surface_rock : visible_surface_coniferous;
	if (heat < 22)
		return humidity < 18 ? visible_surface_dry : visible_surface_green;
	if (heat < 35)
		return humidity < 15   ? visible_surface_desert
			   : humidity < 35 ? visible_surface_dry
							   : visible_surface_green;
	return humidity < 20   ? visible_surface_desert
		   : humidity < 55 ? visible_surface_green
						   : visible_surface_rainforest;
}

MapNode Mapgen::visible_content(const v3pos_t &p, bool use_weather, block_step_t step)
{
	const int surface_y = getGroundLevelAtPointStep({p.X, p.Z}, step);
	const bool solid = visible(p, surface_y, step);
	const bool water = visible_water_level(p);
	if (!solid && !water)
		return visible_transparent;

	const float timeofday = env ? env->getTimeOfDayF() : 0.0f;
	const float totaltime = env ? env->getGameTime() * env->m_time_of_day_speed : 0.0f;
	const bool weather = use_weather && env && env->m_use_weather;
	const v3pos_t climate_p(p.X, solid ? surface_y : water_level, p.Z);
	const auto heat = calcBlockHeat(climate_p, seed, timeofday, totaltime, weather);

	auto node_or = [](content_t content, const MapNode &fallback) {
		return content != CONTENT_IGNORE && content != CONTENT_UNKNOWN &&
							   content != CONTENT_AIR
					   ? MapNode(content, LIGHT_SUN)
					   : fallback;
	};

	Biome *biome = biomegen ? biomegen->calcBiomeAtPoint(
									  v3pos_t(p.X, solid ? surface_y : water_level, p.Z))
							: nullptr;

	if (!solid) {
		if (biome) {
			const bool ice = heat < 0 && p.Y > water_level + heat / 4;
			if (ice)
				return node_or(biome->c_ice, visible_ice);

			const bool water_top = p.Y > water_level - biome->depth_water_top;
			return node_or(
					water_top ? biome->c_water_top : biome->c_water, visible_water);
		}

		return heat < 0 ? visible_ice : visible_water;
	}

	if (biome) {
		const int depth = surface_y - p.Y;
		const int top_depth = std::max<int>(biome->depth_top, 0);
		const int base_filler = std::max<int>(top_depth + biome->depth_filler, 0);

		if (depth < top_depth) {
			// fm: Match generated biome surfaces in the distant preview.
			return node_or(biome->c_top, visible_surface_green);
			// ===
		}

		if (depth < base_filler)
			return node_or(biome->c_filler, visible_surface);

		return node_or(biome->c_stone, visible_surface);
	}

	if (!use_weather)
		return visible_surface_green;

	const auto humidity =
			calcBlockHumidity(climate_p, seed, timeofday, totaltime, weather);
	return visible_surface_by_climate(heat, humidity);
}

weather::heat_t Mapgen::calcBlockHeat(const v3pos_t &p, uint64_t seed, float timeofday,
		float totaltime, bool use_weather)
{
	return m_emerge->biomemgr->calcBlockHeat(p, seed, timeofday, totaltime, use_weather);
}

weather::humidity_t Mapgen::calcBlockHumidity(const v3pos_t &p, uint64_t seed,
		float timeofday, float totaltime, bool use_weather)
{
	return m_emerge->biomemgr->calcBlockHumidity(p, seed, timeofday, totaltime,
			use_weather, getGroundLevelAtPoint({p.X, p.Z}));
}

bool Mapgen::calcBlockWind(const v3pos_t &p, uint64_t seed, float timeofday,
		float totaltime, bool use_weather, weather::wind_t *wind)
{
	return false;
}
