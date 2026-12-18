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

bool onDuty();
// Script fiber only: these wait for the world to stream in and for outfits to load.
bool goOnDuty(int station);
void goOffDuty();
// Appends the player's position and heading to LeonidaFR-positions.txt next to ViceHook.dll.
void savePosition();
// Appends a line to LeonidaFR.log next to ViceHook.dll.
void log(const char* fmt, ...);

}  // namespace duty
