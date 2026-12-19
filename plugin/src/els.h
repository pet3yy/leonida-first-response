// The police car's light and siren panel: a four-place light switch, siren tones, work lights, traffic arrows, radar.
//   Q tap: next stage      Q held: lights off
//   G tap: siren on / off (on puts you in stage 3)      G held: siren burst
//   R tap: wail or phaser
//   1-4 burst, auto, wail, phaser   5-8 alleys, take down, spot   9 0 - = arrows   T the radar page (1-4 are its buttons)
// Every button can be clicked too while the layer leaves the cursor free.
// The game's own horn button works as the siren key too.
#pragma once
#include "main.h"

namespace els {

// From the script thread, once.
void init(HMODULE module);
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

// The chosen siren, 0 wail, 1 phaser or 2 auto (one after the other), remembered in LeonidaFR.ini. FALSE: this game version only has the wail.
int tone();
bool setTone(int tone);
// How strong the alley, take down and spot lights are, 0-4, remembered in LeonidaFR.ini.
int brightness();
void setBrightness(int level);

// Sets off another police car's siren and lights. Three steps, a third of a second apart: STEP 0, 1, 2.
void soundOn(Vehicle v, int step);
// Lights and siren of another police car off.
void off(Vehicle v);

}  // namespace els
