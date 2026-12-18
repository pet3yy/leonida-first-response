// Which way to go: to the patrol car, or to whatever else matters now. One at a time (hud::guide).
#pragma once
#include "main.h"

namespace pointer {

// Every frame from the script loop, after everything that may call mark(): the patrol car, unless mark() was used.
void tick();
// Points at E this frame.
void mark(Entity e, const char* text);

}  // namespace pointer
