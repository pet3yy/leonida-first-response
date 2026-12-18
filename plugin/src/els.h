// Emergency lighting: three light stages, a siren and a hand-held burst for the police car the player drives.
//   J / K: stage up / down      N (the game's horn button; pad: left stick click): siren, which puts you in stage 3
//   E held: siren burst         M: light pattern of the stage, remembered in LeonidaFR.ini
#pragma once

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
// Did a burst start this frame? (until the next tick)
bool burstStarted();

}  // namespace els
