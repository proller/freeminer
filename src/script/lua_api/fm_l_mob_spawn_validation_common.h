#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_environment.h"
#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_validation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/c_content.h"
#include "common/c_converter.h"
#include "daynightratio.h"
#include "emerge.h"
#include "gamedef.h"
#include "lua_api/l_object.h"
#include "mapblock.h"
#include "mapgen/mg_biome.h"
#include "server/fm_mob_sao.h"
#include "server/fm_mob_sao_common.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_path.h"
#include "server/fm_mob_population.h"
#include "server/fm_mob_trace.h"
#include "server.h"
#include "servermap.h"
#include "serverenvironment.h"
#include "server/serveractiveobject.h"
#include "util/numeric.h"

namespace
{
v3bpos_t nodeBlockPosition(v3pos_t pos)
{
	const auto block = [](pos_t node) {
		pos_t result = node / MAP_BLOCKSIZE;
		if (node % MAP_BLOCKSIZE < 0)
			--result;
		return static_cast<bpos_t>(result);
	};
	return {block(pos.X), block(pos.Y), block(pos.Z)};
}

using SpawnLiquidSample = std::pair<std::size_t, double>;

std::optional<SpawnLiquidSample> sampleSpawnLiquid(Map &map, const NodeDefManager *ndef,
		const double position[3], const double box[6], bool swims_in_lava)
{
	const pos_t limit = fm_mob_limits::max_position_nodes;
	const double min_node[] = {std::floor(position[0] + box[0] + 0.51),
			std::floor(position[1] + box[1] + 0.51),
			std::floor(position[2] + box[2] + 0.51)};
	const double max_node[] = {std::floor(position[0] + box[3] + 0.49),
			std::floor(position[1] + box[4] + 0.49),
			std::floor(position[2] + box[5] + 0.49)};
	for (int i = 0; i < 3; ++i) {
		if (!std::isfinite(min_node[i]) || !std::isfinite(max_node[i]) ||
				min_node[i] < -limit || max_node[i] > limit ||
				max_node[i] < min_node[i] || max_node[i] - min_node[i] > 15.0)
			return std::nullopt;
	}
	const pos_t min_x = static_cast<pos_t>(min_node[0]);
	const pos_t min_y = static_cast<pos_t>(min_node[1]);
	const pos_t min_z = static_cast<pos_t>(min_node[2]);
	const pos_t max_x = static_cast<pos_t>(max_node[0]);
	const pos_t max_y = static_cast<pos_t>(max_node[1]);
	const pos_t max_z = static_cast<pos_t>(max_node[2]);
	std::size_t submerged = 0;
	double liquid_heat = 0.0;
	for (pos_t x = min_x; x <= max_x; ++x) {
		for (pos_t y = min_y; y <= max_y; ++y) {
			for (pos_t z = min_z; z <= max_z; ++z) {
				const MapNode node = map.getNodeTry(v3pos_t(x, y, z));
				if (node.getContent() == CONTENT_IGNORE ||
						node.getContent() == CONTENT_UNKNOWN)
					return std::nullopt;
				const ContentFeatures &features = ndef->get(node);
				const bool lava = features.getGroup("lava") > 0;
				const bool matching_liquid =
						swims_in_lava ? lava : features.getGroup("water") > 0 && !lava;
				if (features.liquid_type != LIQUID_NONE && matching_liquid) {
					++submerged;
					liquid_heat += std::clamp(
							features.getGroup("fm_mob_liquid_heat"), -1000, 1000);
				}
			}
		}
	}
	return SpawnLiquidSample{
			submerged, submerged ? liquid_heat / static_cast<double>(submerged) : 0.0};
}
}
