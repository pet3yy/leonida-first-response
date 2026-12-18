// The on-screen pointer to the patrol car: over the car when it is in view, else an arrow showing which way to turn.
#pragma once
#include "main.h"

namespace pointer {

// Every frame from the script loop.
void tick();
// The same pointer for anything else, this frame. FROM_AFAR: with the distance, and an arrow when it is out of view.
void mark(Entity e, const char* text, uint32_t rgba, bool fromAfar);

}  // namespace pointer
