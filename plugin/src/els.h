// Emergency lighting: lights and siren in stages for the police car the player drives, with a small panel.
//   Horn button (VODKA: N, pad: left stick click): off -> lights -> lights + siren -> off
//   B: lights on / off      M: next light pattern
#pragma once

namespace els {

// From the script thread, once.
void init();
// From DllMain on detach.
void shutdown();
// Every frame from the script loop.
void tick();

}  // namespace els
