#pragma once

// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "common/c_converter.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_set>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
struct Candidate
{
	int index;
	std::string key;
	double distance2;
};
}
