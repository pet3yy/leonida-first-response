#include "els.h"

#include "duty.h"
#include "natives.h"
#include "neonmenu.h"

#include <string>

namespace els {
namespace {

constexpr DWORD kLightsKey = 'B', kPatternKey = 'M';
constexpr int kOff = 0, kLights = 1, kSiren = 2;
constexpr int kPatterns = 5;            // the game's siren state: 0 off, 1-5 on
constexpr ULONGLONG kSettleMs = 1000;   // how long the car may take to show what it was told

Vehicle g_car;               // the police car last driven
int g_stage = kOff;
int g_pattern = 1;
bool g_driving = false;
bool g_confirmed = true;     // the car has shown the state it was last told
ULONGLONG g_toldAt = 0;
enum class Siren { Idle, Start, Pattern } g_siren = Siren::Idle;  // what is still to do to get the siren sounding
ULONGLONG g_sirenAt = 0;                                         // and when
bool g_lightsPressed = false, g_patternPressed = false;

// Native id published by the VISE project's reverse engineering (natives.h has it unnamed).
void setSirenState(Vehicle v, int state) { VEHICLE::_0x23E82748BCEE97B8(v, state, 0, 0); }

bool lightsOn() { return VEHICLE::IS_VEHICLE_SIREN_ON(g_car) != FALSE; }

// Lights are the siren state; the sound is a separate mute. Muted while off too, so the game's own button starts with
// lights only, and while nobody is at the wheel. Unmuting lights that already burn stays silent (seen in game: the
// game said the audio was on, nothing was heard); the sound only starts with the lights, switched on by 0x1B91...
// So for the siren: everything off, unmuted, then on again a moment later.
void apply() {
    const bool sound = g_stage == kSiren && g_driving;
    setSirenState(g_car, g_stage == kOff || sound ? 0 : g_pattern);
    VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(g_car, !sound);
    g_toldAt = GetTickCount64();
    g_confirmed = false;
    g_siren = sound ? Siren::Start : Siren::Idle;
    g_sirenAt = g_toldAt + 200;
}

void startSiren() {
    const ULONGLONG now = GetTickCount64();
    if (g_siren == Siren::Idle || now < g_sirenAt) return;
    if (g_siren == Siren::Start) VEHICLE::_0x1B9107B9A2DDFF65(g_car, TRUE);
    else setSirenState(g_car, g_pattern);
    g_siren = g_siren == Siren::Start && g_pattern != 1 ? Siren::Pattern : Siren::Idle;
    g_sirenAt = now + 300;
    g_toldAt = now;
}

void setStage(int stage, const char* why) {
    g_stage = stage;
    apply();
    duty::log("els: stage %d pattern %d (%s)", g_stage, g_pattern, why);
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
        g_pattern = 1;
        g_stage = !lightsOn() ? kOff : VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v) ? kSiren : kLights;
    }
    VEHICLE::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED(v, TRUE);  // the light bar goes dark with the engine off
    setStage(g_stage, "in the car");
}

void watchCar() {
    const ULONGLONG now = GetTickCount64();
    const bool on = lightsOn(), want = g_stage != kOff;
    if (!g_confirmed) {
        if (on == want) {
            g_confirmed = true;
            duty::log("els: car shows lights %d, sound %d after %d ms", on, VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(g_car) != FALSE,
                      static_cast<int>(now - g_toldAt));
        } else if (now - g_toldAt > kSettleMs) {
            duty::log("els: the car did not take stage %d", g_stage);
            g_confirmed = true;
            if (want) {  // a car without emergency lights: don't keep asking
                if (g_driving) showNotification("This car's emergency lights didn't respond");
                g_stage = kOff;
            }
        }
        return;
    }
    if (on == want) return;
    // The lights changed and it wasn't us: at the wheel that is the game's horn button, which flips them. Take it as a
    // step to the next stage. With nobody at the wheel the game switched them off: put them back.
    if (g_driving) setStage((g_stage + 1) % 3, "horn button");
    else if (now - g_toldAt > 2000) apply();
}

// ---- the panel, bottom centre. Units of window height, as the menu; x is divided by the aspect ratio. ----
void slat(float x, float y, float w, float h, uint32_t rgba) {
    const float ar = nm::aspect(), k = h * 0.3f;
    const float p[8] = {0.5f + (x + k) / ar, y, 0.5f + (x + w + k) / ar, y, 0.5f + (x + w) / ar, y + h, 0.5f + x / ar, y + h};
    drawPoly(p, 4, rgba);
}

void drawPanel() {
    constexpr float kCell = 0.125f, kGap = 0.004f, kH = 0.034f, kY = 0.935f, kBar = 0.008f;
    const float x0 = -(3.f * kCell + 2.f * kGap) / 2.f, ar = nm::aspect();

    // light bar: red and blue halves swapping about twice a second
    const bool flip = GetTickCount64() / 250 % 2 != 0;
    constexpr int kSegments = 8;
    const float seg = (3.f * kCell + 2.f * kGap) / kSegments;
    for (int i = 0; i < kSegments; ++i) {
        const bool red = i < kSegments / 2, lit = g_stage != kOff && red == flip;
        slat(x0 + seg * static_cast<float>(i), kY - kBar - 0.004f, seg - 0.003f, kBar,
             red ? (lit ? 0xFF2A4DFF : 0x4A1226D0) : (lit ? 0x2E7BFFFF : 0x12264AD0));
    }

    const std::string pattern = "PATTERN " + std::to_string(g_pattern);
    const struct { const char *key, *label; bool on; } cells[3] = {
        {"B", "LIGHTS", g_stage != kOff}, {"HORN", "SIREN", g_stage == kSiren}, {"M", pattern.c_str(), false}};
    for (int i = 0; i < 3; ++i) {
        const float x = x0 + static_cast<float>(i) * (kCell + kGap), ty = kY + 0.0065f;
        slat(x, kY, kCell, kH, cells[i].on ? 0xFF2E93F0 : 0x140A33E0);
        drawTextFont(cells[i].key, 0.5f + (x + 0.014f) / ar, ty, 0.016f, cells[i].on ? 0xFFFFFFFF : 0x19E6FFFF, 0, 2);
        drawTextFont(cells[i].label, 0.5f + (x + kCell - 0.008f) / ar, ty, 0.016f, cells[i].on ? 0xFFFFFFFF : 0xCDBDFFFF, 2, 2);
    }
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (isUp || wasDown || !g_driving || nm::isOpen()) return;
    if (key == kLightsKey) g_lightsPressed = true;
    if (key == kPatternKey) g_patternPressed = true;
}

}  // namespace

void init() { keyboardHandlerRegister(onKey); }
void shutdown() { keyboardHandlerUnregister(onKey); }

void tick() {
    const Vehicle v = drivenPoliceCar();
    if (g_car.valid() && !ENTITY::DOES_ENTITY_EXIST(g_car)) g_car = Vehicle{}, g_stage = kOff, g_driving = false, g_siren = Siren::Idle;

    if (v.valid() && (!g_driving || v != g_car)) enterCar(v);
    else if (!v.valid() && g_driving) {
        g_driving = false;
        setStage(g_stage, "left the car");  // lights stay on, siren quiet until the player is back
    }
    if (g_car.valid()) {
        if (g_siren != Siren::Idle) startSiren();  // the lights are off and on by our own doing meanwhile
        else watchCar();
    }

    if (g_driving) {
        blockGameKey(kLightsKey);
        blockGameKey(kPatternKey);
        if (g_lightsPressed) setStage(g_stage == kOff ? kLights : kOff, "lights key");
        if (g_patternPressed) {
            g_pattern = g_pattern % kPatterns + 1;
            setStage(g_stage, "pattern key");
        }
        if (!nm::isOpen()) drawPanel();
    }
    g_lightsPressed = g_patternPressed = false;
}

}  // namespace els
