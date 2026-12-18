// The vehicles and people around the player.
#pragma once
#include "main.h"

#include <vector>

namespace traffic {

// Within RADIUS metres of the player, on foot or not. Script thread only.
std::vector<Vehicle> vehicles(float radius);
std::vector<Ped> people(float radius);

}  // namespace traffic
