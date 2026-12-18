#include "els.h"

#include "duty.h"
#include "hud.h"
#include "natives.h"
#include "neonmenu.h"

#include <string>

namespace els {
namespace {

constexpr DWORD kUpKey = 'J', kDownKey = 'K', kPatternKey = 'M', kBurstKey = 'E';
constexpr int kStages = 3, kPatterns = 5;  // the game's siren state: 0 off, 1-5 light patterns
constexpr ULONGLONG kSettleMs = 1000;      // how long the car may take to show what it was told
constexpr ULONGLONG kBurstMs = 800;        // a tap still gives a burst you can hear: the sound needs 0.2 s to start

Vehicle g_car;  // the police car last driven
int g_stage = 0;
bool g_siren = false;  // wanted; only in stage 3
bool g_burst = false;
ULONGLONG g_burstUntil = 0;
int g_pattern[kStages] = {1, 3, 5};  // per stage
bool g_driving = false, g_burstStarted = false;

bool g_confirmed = true;  // the car has shown the state it was last told
ULONGLONG g_toldAt = 0;
enum class Start { None, Lights, Pattern } g_start = Start::None;  // what is still to do to get the siren sounding
ULONGLONG g_startAt = 0;                                          // and when
bool g_sounding = false;
volatile bool g_pressed[256] = {};  // set by the key handler, cleared every tick

// Native id published by the VISE project's reverse engineering (natives.h has it unnamed).
void setSirenState(Vehicle v, int state) { VEHICLE::_0x23E82748BCEE97B8(v, state, 0, 0); }
bool lightsOn() { return VEHICLE::IS_VEHICLE_SIREN_ON(g_car) != FALSE; }
bool wantLights() { return g_stage > 0 || g_burst; }
bool wantSound() { return g_driving && ((g_stage == kStages && g_siren) || g_burst); }
int pattern() { return g_pattern[g_stage ? g_stage - 1 : kStages - 1]; }

// Lights are the siren state; the sound is a separate mute. Muted while off too, so the game's own horn button starts
// with lights only, and while nobody is at the wheel. The sound only starts when the lights are switched on unmuted,
// by 0x1B91... (works in game): so everything off, unmuted, and on again a moment later.
void apply(const char* why) {
    const bool sound = wantSound();
    if (sound && g_sounding) setSirenState(g_car, pattern());  // already sounding: only the pattern may differ
    else {
        setSirenState(g_car, sound || !wantLights() ? 0 : pattern());
        VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(g_car, !sound);
        g_start = sound ? Start::Lights : Start::None;
        g_startAt = GetTickCount64() + 200;
        g_sounding = false;
    }
    g_toldAt = GetTickCount64();
    g_confirmed = false;
    duty::log("els: stage %d pattern %d siren %d burst %d (%s)", g_stage, pattern(), g_siren, g_burst, why);
}

void startSiren() {
    const ULONGLONG now = GetTickCount64();
    if (now < g_startAt) return;
    if (g_start == Start::Lights) VEHICLE::_0x1B9107B9A2DDFF65(g_car, TRUE), g_sounding = true;
    else setSirenState(g_car, pattern());
    g_start = g_start == Start::Lights && pattern() != 1 ? Start::Pattern : Start::None;
    g_startAt = now + 300;
    g_toldAt = now;
}

// The police car the player is driving, or none.
Vehicle drivenPoliceCar() {
    static Vehicle checked;
    static bool police = false;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return {};
    const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(me, FALSE);
    if (!v.valid() || VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != me) return {};
    if (v == duty::patrolCar() || v == g_car) return v;  // g_car: still ours after going off duty in it
    if (v != checked) checked = v, police = duty::isLawVehicle(v);
    return police ? v : Vehicle{};
}

void enterCar(Vehicle v) {
    g_driving = true;
    if (v != g_car) {
        g_car = v;
        g_siren = lightsOn() && VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v);
        g_stage = g_siren ? kStages : lightsOn() ? 2 : 0;
    }
    VEHICLE::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED(v, TRUE);  // the light bar goes dark with the engine off
    g_sounding = false;
    apply("in the car");
}

void watchCar() {
    const ULONGLONG now = GetTickCount64();
    const bool on = lightsOn(), want = wantLights();
    if (!g_confirmed) {
        if (on == want) g_confirmed = true;
        else if (now - g_toldAt > kSettleMs) {
            duty::log("els: the car did not take stage %d", g_stage);
            g_confirmed = true;
            if (want) {  // a car without emergency lights: don't keep asking
                if (g_driving) showNotification("This car's emergency lights didn't respond");
                g_stage = 0, g_siren = false;
            }
        }
        return;
    }
    if (on == want) return;
    // The lights changed and it wasn't us: at the wheel that is the game's horn button, which flips them. It is our
    // siren button. With nobody at the wheel the game switched them off: put them back.
    g_sounding = false;
    if (g_driving) g_siren = !(g_siren && g_stage == kStages), g_stage = kStages, apply("horn button");
    else if (now - g_toldAt > 2000) apply("put back");
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (!isUp && !wasDown && key < 256 && g_driving && !nm::isOpen()) g_pressed[key] = true;
}
bool pressed(DWORD key) { const bool p = g_pressed[key]; return g_pressed[key] = false, p; }

const wchar_t* kStageNames[kStages] = {L"Stage1", L"Stage2", L"Stage3"};

}  // namespace

void init() {
    const std::wstring ini = duty::modsFile(L"LeonidaFR.ini");
    for (int i = 0; i < kStages; ++i) {
        const int p = static_cast<int>(GetPrivateProfileIntW(L"LightPatterns", kStageNames[i], g_pattern[i], ini.c_str()));
        if (p >= 1 && p <= kPatterns) g_pattern[i] = p;
    }
    keyboardHandlerRegister(onKey);
}
void shutdown() { keyboardHandlerUnregister(onKey); }

bool driving() { return g_driving; }
int stage() { return g_stage; }
bool burstStarted() { return g_burstStarted; }

void tick() {
    g_burstStarted = false;
    const ULONGLONG now = GetTickCount64();
    const Vehicle v = drivenPoliceCar();
    if (g_car.valid() && !ENTITY::DOES_ENTITY_EXIST(g_car))
        g_car = Vehicle{}, g_stage = 0, g_siren = g_burst = g_driving = g_sounding = false, g_start = Start::None;

    if (v.valid() && (!g_driving || v != g_car)) enterCar(v);
    else if (!v.valid() && g_driving) {
        g_driving = g_burst = false;
        apply("left the car");  // lights stay on, siren quiet until the player is back
    }
    if (g_car.valid()) {
        if (g_start != Start::None) startSiren();  // the lights are off and on by our own doing meanwhile
        else watchCar();
    }

    const bool up = pressed(kUpKey), down = pressed(kDownKey), next = pressed(kPatternKey), burst = pressed(kBurstKey);
    if (!g_driving) return;
    for (const DWORD k : {kUpKey, kDownKey, kPatternKey, kBurstKey}) blockGameKey(static_cast<int>(k));
    if (up != down && g_stage + (up ? 1 : -1) >= 0 && g_stage + (up ? 1 : -1) <= kStages) {
        g_stage += up ? 1 : -1;
        if (g_stage < kStages) g_siren = false;
        apply("stage key");
    }
    if (next && g_stage) {
        int& p = g_pattern[g_stage - 1];
        p = p % kPatterns + 1;
        WritePrivateProfileStringW(L"LightPatterns", kStageNames[g_stage - 1], std::to_wstring(p).c_str(), duty::modsFile(L"LeonidaFR.ini").c_str());
        apply("pattern key");
    }
    if (burst) {
        g_burstStarted = true;
        g_burstUntil = now + kBurstMs;
        if (!g_burst) g_burst = true, apply("burst");
    } else if (g_burst && now > g_burstUntil && !(GetAsyncKeyState(kBurstKey) & 0x8000)) g_burst = false, apply("burst over");
    if (!nm::isOpen()) hud::elsPanel({g_stage, g_siren && g_stage == kStages, g_burst, pattern()}, now);
}

}  // namespace els
