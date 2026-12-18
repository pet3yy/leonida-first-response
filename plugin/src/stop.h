// Traffic stops: signal a car to pull over, talk to the driver through a menu, check, search, ticket or arrest.
#pragma once
#include <string>

namespace stop {

// From the script thread, once.
void init();
// From DllMain on detach.
void shutdown();
// Every frame from the script loop.
void tick();
// Going off duty: lets everyone go.
void cancel();
// "3 stops, 1 ticket, 1 arrest" since the last call; empty without stops.
std::string takeReport();

}  // namespace stop
