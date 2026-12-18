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

constexpr uint32_t kSirenPart = 0xE98F6CA0;  // the police car's siren, a vehicle part like any other

// The tones that siren has, in the order they take turns. The game picks one from the driver's controls (read in its
// exe, build 1.0.2.1): horn left alone, horn held, horn held with the stick forward. What the last two are called is
// not in there.
struct Tone {
    const char* name;
    bool horn, forward;
};
constexpr Tone kTones[] = {{"WAIL", false, false}, {"TONE 2", true, false}, {"TONE 3", true, true}};
constexpr ULONGLONG kOwnPressMs = 1500;
constexpr int kToneCount = static_cast<int>(sizeof(kTones) / sizeof(kTones[0]));
constexpr Hash kHorn = 0x63A0D258, kForward = 0x8A81C00C;  // INPUT_VEH_HORN, INPUT_VEH_MOVE_UD

Vehicle g_car;  // the police car last driven
int g_stage = 0;
bool g_siren = false;  // wanted; only in stage 3
bool g_burst = false;
ULONGLONG g_burstUntil = 0;
int g_pattern[kStages] = {1, 3, 5};  // per stage
bool g_driving = false;
int g_tone = 0;
ULONGLONG g_toneAt = 0;  // when it began
ULONGLONG g_heldAt = 0;  // when we last held the horn control

// The player's own horn key. While we hold that control the game can't see it, so it is watched here.
// shortcut: a pad's horn button goes unseen during those tones; read XInput if somebody misses it.
volatile DWORD g_hornKey = 'N', g_lastKey = 0;  // N is VODKA's default; another one is noticed when it's used
volatile ULONGLONG g_hornAt = 0, g_lastKeyAt = 0;

bool g_confirmed = true;  // the car has shown the state it was last told
ULONGLONG g_toldAt = 0;
enum class Start { None, Lights, Pattern } g_start = Start::None;  // what is still to do to get the siren sounding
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
int patternNow() { return g_pattern[g_stage ? g_stage - 1 : kStages - 1]; }

// Every frame while the siren sounds: works its controls for the tone whose turn it is.
void playTones(ULONGLONG now) {
    static bool settled = true;
    if (now - g_toneAt > kToneMs) g_tone = (g_tone + 1) % kToneCount, g_toneAt = now, settled = false;
    const Tone& t = kTones[g_tone];
    if (!settled && now - g_toneAt > 500) {
        settled = true;
        if (!t.horn) setSirenState(g_car, patternNow());  // while the horn is held the game shows a pattern of its own
        duty::log("els: siren %s, horn %.2f, stick %.2f", t.name, PAD::GET_CONTROL_NORMAL(0, kHorn), PAD::GET_CONTROL_NORMAL(0, kForward));
    }
    if (t.horn) PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kHorn, 1.0f), g_heldAt = now;
    if (t.forward) PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kForward, -1.0f);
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
        if (sound && !duty::hasPart(g_car, kSirenPart)) addVehiclePart(g_car, kSirenPart);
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
    if (g_start == Start::Lights) {
        VEHICLE::_0x1B9107B9A2DDFF65(g_car, TRUE);
        g_sounding = true, g_tone = 0, g_toneAt = now;
        duty::log("els: siren on, its part on the car: %d", duty::hasPart(g_car, kSirenPart));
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
            if (want && now - g_heldAt > kOwnPressMs) {  // a car without emergency lights: don't keep asking
                if (g_driving) showNotification("This car's emergency lights didn't respond");
                g_stage = 0, g_siren = false;
            }
        }
        return;
    }
    if (on == want) return;
    // The lights changed and it wasn't us: at the wheel that is the game's horn button, which flips them. It is our
    // siren button. With nobody at the wheel the game switched them off: put them back.
    // Unless we held that button a moment ago and the player didn't touch it: let go too soon, it counts as a tap.
    g_sounding = false;
    if (g_driving && now - g_heldAt < kOwnPressMs && now - g_hornAt > kOwnPressMs) apply("our own horn press");
    else if (g_driving) g_siren = !(g_siren && g_stage == kStages), g_stage = kStages, apply("horn button");
    else if (now - g_toldAt > 2000) apply("put back");
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (!isUp && !wasDown) {
        g_lastKey = key, g_lastKeyAt = GetTickCount64();
        if (key == g_hornKey) g_hornAt = g_lastKeyAt;
    }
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
    static ULONGLONG hornSeen = 0;
    const ULONGLONG hornAt = g_hornAt;
    if (hornAt != hornSeen && g_sounding && g_siren && kTones[g_tone].horn) g_siren = false, apply("horn key");
    hornSeen = hornAt;
    if (now - g_heldAt > 500 && now - g_lastKeyAt < 100 && g_lastKey != g_hornKey && PAD::IS_CONTROL_JUST_PRESSED(0, kHorn))
        g_hornKey = g_lastKey, g_hornAt = now, duty::log("els: the horn key is %lu", static_cast<unsigned long>(g_lastKey));
    if (g_burst && now > g_burstUntil && !(GetAsyncKeyState(static_cast<int>(g_sirenKey.key)) & 0x8000)) g_burst = false, apply("burst over");

    if (g_sounding) playTones(now);
    if (!nm::isOpen()) hud::elsPanel({g_stage, g_siren && g_stage == kStages, g_burst, kTones[g_tone].name}, now);
}

}  // namespace els
