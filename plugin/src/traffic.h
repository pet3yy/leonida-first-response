// The vehicles and police officers around the player, kept up to date a little each frame. Script thread only.
#pragma once
#include "main.h"

#include <vector>

namespace traffic {

constexpr float kVehicleRange = 60.f, kOfficerRange = 80.f, kPeopleRange = 60.f;  // metres

// Once, when the plugin starts.
void init();
// Every frame. Looks only for what was asked for in the last seconds, and never longer than a fixed slice of a frame.
void tick();

// As of the last finished look, at most about a second ago; an entity may be gone since. Empty right after the first call.
const std::vector<Vehicle>& vehicles();
const std::vector<Ped>& officers();
// Everyone within kPeopleRange of AROUND, officers and the player too, dead or alive.
const std::vector<Ped>& people(Vector3 around);

}  // namespace traffic
