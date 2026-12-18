#include "els.h"

#include "duty.h"
#include "hud.h"
#include "natives.h"
#include "neonmenu.h"

#include <string>

namespace els {
namespace {

constexpr int kStages = 3, kPatterns = 5;  // the game's siren state: 0 off, 1-5 light patterns
constexpr ULONGLONG kSettleMs = 1000;      // how long the car may take to show what it was told
constexpr ULONGLONG kBurstMs = 800;        // at least, so it can be heard: the sound needs 0.2 s to start
constexpr ULONGLONG kToneMs = 5500;        // how long one siren sounds before the next

// The game's own sirens: parts of one slot, each the siren of another of its vehicles (Kerosene's vehicle_model_parts).
struct Tone {
    const char* name;
    uint32_t part;
    int shift;  // how far its siren state is from stage 3's pattern: the state may choose the sound too
};
constexpr Tone kTones[] = {{"POLICE", 0xE98F6CA0, 0}, {"MOTORBIKE", 0xDF00DD2C, 2}, {"RIOT VAN", 0x0E9C0DE4, 1},
                           {"BOAT", 0xDA316D9E, 3}, {"AMBULANCE", 0x1C31DB84, 4}, {"QUAD", 0xE2AC8285, 1}};
constexpr int kToneCount = static_cast<int>(sizeof(kTones) / sizeof(kTones[0]));

Vehicle g_car;  // the police car last driven
int g_stage = 0;
bool g_siren = false;  // wanted; only in stage 3
bool g_burst = false;
ULONGLONG g_burstUntil = 0;
int g_pattern[kStages] = {1, 3, 5};  // per stage
bool g_driving = false;
int g_tone = 0;
int g_only = -1;         // the one siren to stay on, chosen in the menu to listen to it; -1: they take turns
ULONGLONG g_toneAt = 0;  // when it began

bool g_confirmed = true;  // the car has shown the state it was last told
ULONGLONG g_toldAt = 0;
enum class Start { None, Unmute, Lights, Pattern } g_start = Start::None;  // what is still to do to get the siren sounding
ULONGLONG g_startAt = 0;                                          // and when
bool g_sounding = false;

// A key with one job for a tap and another for holding it.
struct TapHold {
    DWORD key;
    ULONGLONG holdMs;
    volatile bool pressed, released;  // set by the key handler
    bool active, held;
    ULONGLONG at;

    enum class Did { Nothing, Tap, Hold };
    Did tick(ULONGLONG now) {
        if (pressed) pressed = false, active = true, held = false, at = now;
        const bool up = released;
        released = false;
        if (!active) return Did::Nothing;
        if (up) return active = false, held ? Did::Nothing : Did::Tap;
        if (!held && now - at >= holdMs) return held = true, Did::Hold;
        return Did::Nothing;
    }
};
TapHold g_lightsKey{'Q', 450, false, false, false, false, 0}, g_sirenKey{'G', 250, false, false, false, false, 0};

// Native id published by the VISE project's reverse engineering (natives.h has it unnamed).
void setSirenState(Vehicle v, int state) { VEHICLE::_0x23E82748BCEE97B8(v, state, 0, 0); }
bool lightsOn() { return VEHICLE::IS_VEHICLE_SIREN_ON(g_car) != FALSE; }
bool wantLights() { return g_stage > 0 || g_burst; }
bool wantSound() { return g_driving && ((g_stage == kStages && g_siren) || g_burst); }
int patternNow() {
    const int p = g_pattern[g_stage ? g_stage - 1 : kStages - 1];
    return g_stage == kStages && g_siren && g_only < 0 ? (p - 1 + kTones[g_tone].shift) % kPatterns + 1 : p;
}
void putTone() {
    for (const Tone& t : kTones)
        if (t.part != kTones[g_tone].part && duty::hasPart(g_car, t.part)) removeVehiclePart(g_car, t.part);
    if (!duty::hasPart(g_car, kTones[g_tone].part)) addVehiclePart(g_car, kTones[g_tone].part);
}

// From one siren to the next. Lights out alone doesn't end the sound (leonida-patrol's notes), and then the car would go
// on with the old one: so silenced and switched off first, and a moment for the new part to load.
void changeTone(const char* why) {
    VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(g_car, TRUE);
    setSirenState(g_car, 0);
    VEHICLE::_0x1B9107B9A2DDFF65(g_car, FALSE);
    putTone();
    g_start = Start::Unmute, g_startAt = GetTickCount64() + 300;
    g_toldAt = GetTickCount64();
    g_sounding = g_confirmed = false;
    duty::log("els: to siren %s (%s)", kTones[g_tone].name, why);
}

// Lights are the siren state; the sound is a separate mute. Muted while off too, so the game's own horn button starts
// with lights only, and while nobody is at the wheel. The sound only starts when the lights are switched on unmuted,
// by 0x1B91... (works in game): so everything off, unmuted, and on again a moment later.
// Lights that just went out need the same: told the state it already has, the car does nothing.
void apply(const char* why) {
    const bool sound = wantSound();
    if (sound && g_sounding) setSirenState(g_car, patternNow());  // already sounding: only the pattern may differ
    else {
        const bool fromOff = sound || (wantLights() && !lightsOn());
        setSirenState(g_car, fromOff || !wantLights() ? 0 : patternNow());
        VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(g_car, !sound);
        if (sound) putTone();
        g_start = sound ? Start::Lights : fromOff ? Start::Pattern : Start::None;
        g_startAt = GetTickCount64() + 200;
        g_sounding = false;
    }
    g_toldAt = GetTickCount64();
    g_confirmed = false;
    duty::log("els: stage %d pattern %d siren %d burst %d (%s)", g_stage, patternNow(), g_siren, g_burst, why);
}

void startSiren() {
    const ULONGLONG now = GetTickCount64();
    if (now < g_startAt) return;
    if (g_start == Start::Unmute) {
        VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(g_car, FALSE);
        g_start = Start::Lights, g_startAt = now + 100;
        return;
    }
    if (g_start == Start::Lights) {
        VEHICLE::_0x1B9107B9A2DDFF65(g_car, TRUE);
        g_sounding = true, g_toneAt = now;
        int others = 0;
        for (const Tone& t : kTones) others += t.part != kTones[g_tone].part && duty::hasPart(g_car, t.part);
        duty::log("els: siren %s, state %d, part on the car: %d, others still on it: %d", kTones[g_tone].name, patternNow(), duty::hasPart(g_car, kTones[g_tone].part), others);
    } else setSirenState(g_car, patternNow());
    g_start = g_start == Start::Lights && patternNow() != 1 ? Start::Pattern : Start::None;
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
        if (on == want) g_confirmed = now - g_toldAt > 300;  // it may still be on its way out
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
    for (TapHold* k : {&g_lightsKey, &g_sirenKey}) {
        if (key != k->key) continue;
        if (isUp) k->released = true;
        else if (!wasDown && g_driving && !nm::isOpen()) k->pressed = true;
    }
}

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

void soundOn(Vehicle v, int step) {
    if (step == 0) setSirenState(v, 0), VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, FALSE);
    else if (step == 1) VEHICLE::_0x1B9107B9A2DDFF65(v, TRUE);
    else setSirenState(v, g_pattern[kStages - 1]);
}

bool driving() { return g_driving; }
int stage() { return g_stage; }
int pattern(int s) { return g_pattern[s - 1]; }
void setPattern(int s, int p) {
    g_pattern[s - 1] = p;
    WritePrivateProfileStringW(L"LightPatterns", kStageNames[s - 1], std::to_wstring(p).c_str(), duty::modsFile(L"LeonidaFR.ini").c_str());
    if (g_driving && g_stage == s) apply("pattern chosen");
}

std::vector<std::string> sirens() {
    std::vector<std::string> names = {"All in Turn"};
    for (const Tone& t : kTones) names.push_back(t.name);
    return names;
}
void chooseSiren(int i) {
    g_only = i - 1;
    if (i) g_tone = i - 1;
    if (wantSound()) changeTone("menu");
}

void tick() {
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

    const TapHold::Did lights = g_lightsKey.tick(now), siren = g_sirenKey.tick(now);
    if (!g_driving) return;
    for (const TapHold* k : {&g_lightsKey, &g_sirenKey}) blockGameKey(static_cast<int>(k->key));
    if (lights == TapHold::Did::Tap) {
        g_stage = g_stage % kStages + 1;
        if (g_stage < kStages) g_siren = false;
        apply("next stage");
    } else if (lights == TapHold::Did::Hold && g_stage) g_stage = 0, g_siren = false, apply("lights off");
    if (siren == TapHold::Did::Tap) g_siren = !(g_siren && g_stage == kStages), g_stage = kStages, apply("siren key");
    else if (siren == TapHold::Did::Hold) g_burst = true, g_burstUntil = now + kBurstMs, apply("burst");
    if (g_burst && now > g_burstUntil && !(GetAsyncKeyState(static_cast<int>(g_sirenKey.key)) & 0x8000)) g_burst = false, apply("burst over");

    if (g_sounding && !g_burst && g_start == Start::None && g_only < 0 && now - g_toneAt > kToneMs) g_tone = (g_tone + 1) % kToneCount, changeTone("their turn");
    if (!nm::isOpen()) hud::elsPanel({g_stage, g_siren && g_stage == kStages, g_burst, kTones[g_tone].name}, now);
}

}  // namespace els
