// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "mapblock.h"

struct MapBlock::FmSerializationData
{
	std::shared_ptr<light_points_t> light_points;
	std::string stored_static_data;
};
