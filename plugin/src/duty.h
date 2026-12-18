// Going on and off duty: station teleport and uniform.
#pragma once
#include "main.h"

#include <vector>

namespace duty {

struct Station {
    const char* agency;  // full name, e.g. "Vice City Police Department"
    const char* short_;  // e.g. "VCPD"
    const char* place;   // e.g. "Tequesta"
    const char* code;    // the game's ped-name code for that force: s_<m|f>_x_<code>_police*_00
    float x, y;
};
const std::vector<Station>& stations();

// GTA VI has no separate police car models: a patrol car is a normal model with one of its police presets put on.
struct PatrolCar {
    const char* code;  // the force's, as Station::code
    const char* name;
    const char* model;
    uint32_t preset;
    uint32_t livery, lights;  // the force's markings and light set; lights 0: the preset's own
};
// The cars the station's force drives, its default first.
std::vector<PatrolCar> patrolCars(int station);
// Does the game count it as a law enforcement vehicle?
bool isLawVehicle(Vehicle v);

bool onDuty();
// The car brought at the start of the shift; none off duty.
Vehicle patrolCar();
// Script fiber only: these wait for the world to stream in and for outfits to load.
bool goOnDuty(int station, int car, int uniformKind);
void goOffDuty();
// Every frame from the script loop: keeps the real police off the player, and police cars unlocked, while on duty.
void tick();
// Once, before the loop: undoes a wanted level limit left by a plugin reload in the middle of a shift.
void init();
// Appends the player's position and heading to LeonidaFR-positions.txt next to ViceHook.dll.
void savePosition();
// Appends a line to LeonidaFR.log next to ViceHook.dll.
void log(const char* fmt, ...);

}  // namespace duty
