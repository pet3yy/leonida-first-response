// The chosen patrol car, live beside the menu: the real car, high above the player, in front of a camera of its own.
#pragma once
#include "duty.h"

namespace preview {

// Every frame from the script loop, after the menu: the car to show, or null. Draws, and moves the camera.
void tick(const duty::PatrolCar* want);
// Every frame from the spawner's script: makes and removes the cars, which waits.
void work();

}  // namespace preview
