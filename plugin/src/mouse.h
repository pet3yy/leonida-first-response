// Takes the mouse from the camera while the menu window is open, and gives it back. Any thread.
#pragma once

namespace mouse {

// WANTED: from now on, until told otherwise. Taking it can need a moment in which keys must not be kept from the layer.
void take(bool wanted);
bool busy();
// How far the mouse was moved, in pixels, since the last call, while the layer holds the cursor in place. FALSE: it
// doesn't, so the real cursor is the pointer.
bool moved(int* dx, int* dy);

}  // namespace mouse
