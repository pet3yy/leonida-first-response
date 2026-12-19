// What differs between the two hosts this plugin runs in: VISE, and ViceHook. Under VISE the calls in main.h go to
// VISE's own ViceHook.dll, which leaves out hooks and outfits, gives no weapons, and finds a new ped or car by looking
// for the nearest of that model. Script fiber only, shutdown aside.
#pragma once
#include "main.h"

namespace host {

// Waits for VISE's greeting when VISE is what loaded us; it comes after DllMain, so maybe after the first frame.
void init();
// True once, for whoever ends the plugin first: VISE's shutdown call or DllMain.
bool ending();

// Calls DETOUR in place of the game function AT. ORIGINAL receives the way to call the function itself.
bool hook(HMODULE module, void* at, void* detour, void** original);

// As in main.h; under VISE they give the very entity that was made, also next to others of the same model.
bool spawnPed(uint64_t model, Vector3 pos, float heading, Ped* out);
bool spawnVehicle(uint64_t model, Vector3 pos, float heading, Vehicle* out);

// True once the ped has it. VISE's copy passes the weapon in the wrong place and says it went well.
bool giveWeapon(Ped ped, uint32_t weapon);

uint32_t outfitSave(Ped ped);
bool outfitApply(Ped ped, uint32_t outfit);
void outfitRelease(uint32_t outfit);

}  // namespace host
