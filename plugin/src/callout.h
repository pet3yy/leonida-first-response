// Callouts: dispatch calls one in, the player accepts, follows the route and deals with it. So far: terrorist shooting.
#pragma once
#include <string>

namespace callout {

// From the script thread, once.
void init();
// From DllMain on detach.
void shutdown();
// Every frame from the script loop.
void tick();
// Every frame from a script of its own: makes the people and cars. The game takes many frames for each, and the siren,
// the keys and the screen mustn't wait for that.
void work();

// Dispatch calls in a terrorist shooting at a public place nearby. Script loop only, on duty.
void summon();
// Waiting for the player's answer now? Nothing else should ask for a key then.
bool offered();
bool running();
// Ends it, whatever the state. WHY goes to the log.
void cancel(const char* why);
// "2 callouts" since the last call; empty without any.
std::string takeReport();

}  // namespace callout
