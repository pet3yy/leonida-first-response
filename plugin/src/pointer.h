// Which way to go: to the patrol car, or to whatever else matters now. One at a time (hud::guide).
#pragma once
#include "main.h"

namespace pointer {

// Every frame from the script loop, after everything that may call mark(): the patrol car, unless mark() was used.
void tick();
// Points at E this frame; only the first call in a frame counts.
void mark(Entity e, const char* text);
// The same for a place. WHAT: the thing there, so that the arrow turns smoothly only while it stays the same one.
void mark(Vector3 to, const char* text, Entity what = {});

}  // namespace pointer
