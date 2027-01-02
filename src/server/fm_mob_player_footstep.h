// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <string>

class ServerEnvironment;
class PlayerSAO;
class RemotePlayer;

void fm_mob_player_footstep(ServerEnvironment &env, PlayerSAO &player,
		RemotePlayer &remote, const std::string &player_name, float &cooldown,
		float dtime);
