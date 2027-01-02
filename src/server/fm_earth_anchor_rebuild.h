// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include "irr_v3d.h"

struct FmEarthMobAnchorRebuildResult;
class ServerMap;
class EmergeManager;
class Mapgen;

// Rebuild one Earth anchor chunk on the emerge worker without committing map data.
void fm_rebuild_earth_mob_anchors(ServerMap *map, EmergeManager *emerge, Mapgen *mapgen,
		const v3pos_t &position, FmEarthMobAnchorRebuildResult *result);
