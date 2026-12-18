// Emergency lighting: three light stages, a siren and a hand-held burst for the police car the player drives.
//   Q tap: next stage      Q held: lights off
//   G tap: siren on / off (on puts you in stage 3)      G held: siren burst
// The siren changes its type by itself while it sounds. The game's own horn button works as the siren key too.
#pragma once
#include "main.h"

#include <string>
#include <vector>

namespace els {

// From the script thread, once.
void init();
// From DllMain on detach.
void shutdown();
// Every frame from the script loop.
void tick();

// Is the player at the wheel of a police car?
bool driving();
// 0 off, 1-3.
int stage();
// The light pattern (1-5) of a stage (1-3), remembered in LeonidaFR.ini.
int pattern(int stage);
void setPattern(int stage, int pattern);
// The game's sirens: 0 all in turn, else that one stays on, to listen to it. Not remembered.
std::vector<std::string> sirens();
void chooseSiren(int i);

// Sets off another police car's siren and lights. Three steps, a third of a second apart: STEP 0, 1, 2.
void soundOn(Vehicle v, int step);

}  // namespace els
