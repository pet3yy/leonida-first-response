#include "els.h"

#include "duty.h"
#include "host.h"
#include "hud.h"
#include "natives.h"
#include "neonmenu.h"
#include "traffic.h"
#include "ui.h"
#include "world.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

namespace els {
namespace {

constexpr int kStages = 3, kPatterns = 5;  // the game's siren state: 0 off, 1-5 light patterns
constexpr ULONGLONG kSettleMs = 1000;      // how long the car may take to show what it was told
constexpr ULONGLONG kBurstMs = 800;        // at least, so it can be heard: the sound needs 0.2 s to start
constexpr ULONGLONG kPhaserAfterMs = 600;  // the siren starts on the wail; a horn held from the very start is untried

constexpr uint32_t kSirenPart = 0xE98F6CA0;  // the police car's siren, a vehicle part like any other

// The tones to choose from. The siren plays the wail, and the phaser for as long as the horn is held (read in the
// game's exe, build 1.0.2.1). It has more, left out because the user doesn't like them.
// AUTO swaps them, only when picked.
constexpr int kPhaser = 1, kAuto = 2;
const char* const kTones[] = {"WAIL", "PHASER", "AUTO"};
constexpr ULONGLONG kAutoWailMs = 8000, kAutoPhaserMs = 4000;

Vehicle g_car;  // the police car last driven
int g_stage = 0;
bool g_siren = false;  // wanted; only in stage 3
bool g_burst = false;
ULONGLONG g_burstUntil = 0;
int g_pattern[kStages] = {1, 3, 5};  // per stage
bool g_driving = false;
int g_tone = 0;           // the chosen one, index into kTones
ULONGLONG g_soundAt = 0;  // when the siren began

// The panel's other buttons. These lights stay on when the player gets out, to work by at a stop.
using hud::Btn;
constexpr unsigned kLeftAlley = 1, kRightAlley = 2, kTakeDown = 4, kSpot = 8;
unsigned g_scene = 0;
Btn g_arrows = Btn::None;
float g_brightness[] = {4.f, 12.f, 40.f, 120.f, 400.f};  // DRAW_LIGHT_WITH_RANGE's unit isn't known, so it's a setting
int g_bright = 2;
bool g_radar = false, g_rear = false, g_locked = false;
int g_target = -1, g_fastest = -1;
std::atomic<unsigned> g_pressed{0};  // bit 0-11 the number row from 1 to =, 12 T; set by the key handler

// What the game knows about the horn button; the siren of the player's car has a pointer to it. Flags: 2 held, 32 down.
struct HornPress {
    float start, holdAfter, time;
    uint8_t flags;
};
constexpr size_t kHornPressAt = 0xC0;  // that pointer's place in the siren; the pattern below contains it too

// The game's update of that siren. For the phaser it is shown a horn that is held. Holding the real control for it
// doesn't work: scripts miss a few frames in a hundred, the game takes the gaps for taps, and a tap ends the siren.
using SirenUpdate = void (*)(uint8_t* siren);
SirenUpdate g_sirenUpdate = nullptr;
std::atomic<bool> g_phaser{false};
std::atomic<int> g_inUpdate{0};
void sirenUpdate(uint8_t* siren) {
    ++g_inUpdate;
    if (g_phaser) {
        HornPress held{0.f, 0.f, 1.f, 2 | 32};
        HornPress*& press = *reinterpret_cast<HornPress**>(siren + kHornPressAt);
        HornPress* const real = press;
        press = &held;
        g_sirenUpdate(siren);
        press = real;
    } else g_sirenUpdate(siren);
    --g_inUpdate;
}
void hookSiren(HMODULE module) {
    int found = 0;
    void* const at = patternFind("41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 58 C5 F8 29 74 24 40 48 89 CE 48 8B 49 48 48 8B 05 ? ? ? ? "
                                 "48 8B 96 C0 00 00 00 4C 8D 66 40 48 8B 49 10 C5 FA 10 41 68", &found);
    const bool ok = found == 1 && host::hook(module, at, reinterpret_cast<void*>(&sirenUpdate), reinterpret_cast<void**>(&g_sirenUpdate));
    duty::log("els: siren tones: %s (%d found)", ok ? "ready" : "not in this game version, wail only", found);
}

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
TapHold g_lightsKey{'Q', 450, false, false, false, false, 0}, g_sirenKey{'G', 250, false, false, false, false, 0}, g_toneKey{'R', 450, false, false, false, false, 0};

// Native id published by the VISE project's reverse engineering (natives.h has it unnamed).
void setSirenState(Vehicle v, int state) { VEHICLE::_0x23E82748BCEE97B8(v, state, 0, 0); }
bool lightsOn() { return VEHICLE::IS_VEHICLE_SIREN_ON(g_car) != FALSE; }
bool wantLights() { return g_stage > 0 || g_burst; }
bool wantSound() { return g_driving && ((g_stage == kStages && g_siren) || g_burst); }
int patternNow() { return g_pattern[g_stage ? g_stage - 1 : kStages - 1]; }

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
        g_sounding = true, g_soundAt = now;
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

void setArrows(Btn which) {
    g_arrows = which;
    if (which == Btn::None) VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(g_car, TRUE, FALSE), VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(g_car, FALSE, FALSE);
}
void setScene(unsigned on) {
    if ((g_scene ^ on) & kTakeDown) VEHICLE::SET_VEHICLE_FULLBEAM(g_car, (on & kTakeDown) != 0);
    g_scene = on;
}

void enterCar(Vehicle v) {
    g_driving = true;
    if (v != g_car) {
        if (world::there(g_car)) setScene(0), setArrows(Btn::None);
        g_scene = 0, g_arrows = Btn::None;
        g_car = v;
        g_siren = lightsOn() && VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v);
        g_stage = g_siren ? kStages : lightsOn() ? 2 : 0;
    }
    g_target = g_fastest = -1, g_locked = false;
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

constexpr int kRowKeys[12] = {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0', VK_OEM_MINUS, VK_OEM_PLUS};
constexpr int kPageKey = 'T';

void setStage(int stage, const char* why) {
    g_stage = stage;
    if (stage < kStages) g_siren = false;
    apply(why);
}
void burst(ULONGLONG now) { g_burst = true, g_burstUntil = now + kBurstMs, apply("burst"); }

// A button of the panel, by its key or the mouse.
void press(Btn b, ULONGLONG now) {
    const auto tone = [](int t) {  // the one that's sounding: silence; any other: that one, sounding
        const bool same = g_siren && g_stage == kStages && g_tone == t;
        if (!same && !setTone(t)) return showNotification("Only the wail works in this game version");
        if (same || !g_siren || g_stage != kStages) g_siren = !same, g_stage = kStages, apply("tone button");
    };
    switch (b) {
        case Btn::Man: burst(now); break;
        case Btn::Auto: tone(kAuto); break;
        case Btn::Wail: tone(0); break;
        case Btn::Phaser: tone(kPhaser); break;
        case Btn::LeftAlley: case Btn::RightAlley: case Btn::TakeDown: case Btn::Spot:
            setScene(g_scene ^ 1u << (static_cast<int>(b) - static_cast<int>(Btn::LeftAlley)));
            duty::log("els: scene lights %u", g_scene);
            break;
        case Btn::ArrowLeft: case Btn::ArrowBoth: case Btn::ArrowRight: case Btn::ArrowWarn:
            setArrows(g_arrows == b ? Btn::None : b);
            duty::log("els: arrows %d", static_cast<int>(g_arrows));
            break;
        case Btn::Front: case Btn::Rear: g_rear = b == Btn::Rear, g_locked = false, g_target = -1; break;
        case Btn::Lock: g_locked = !g_locked && g_target >= 0; break;
        case Btn::Clear: g_locked = false, g_target = g_fastest = -1; break;
        case Btn::TabLights: g_radar = false; break;
        case Btn::TabRadar: g_radar = true; break;
        case Btn::Stage0: case Btn::Stage1: case Btn::Stage2: case Btn::Stage3:
            setStage(static_cast<int>(b) - static_cast<int>(Btn::Stage0), "switch");
            break;
        default: break;
    }
}

// Lights of our own around the car: they last one frame, so every frame.
void shine() {
    if (!g_scene) return;
    const Vector3 p = world::at(g_car), f = ENTITY::GET_ENTITY_FORWARD_VECTOR(g_car);
    if (world::apart(p, world::at(world::me())) > 120.f) return;
    const auto light = [&](Vector3 at, float range) { GRAPHICS::DRAW_LIGHT_WITH_RANGE(at, 255, 246, 226, range, g_brightness[g_bright]); };
    const auto beside = [&](float ahead, float right, float up) { return world::v3(p.x + f.x * ahead + f.y * right, p.y + f.y * ahead - f.x * right, p.z + up); };
    if (g_scene & kLeftAlley) light(beside(0.f, -5.f, 2.f), 12.f);
    if (g_scene & kRightAlley) light(beside(0.f, 5.f, 2.f), 12.f);
    if (g_scene & kTakeDown) light(beside(9.f, 0.f, 2.f), 16.f);
    if (g_scene & kSpot) {  // where the camera looks; it stays put once the player is out
        static Vector3 way;
        if (g_driving) {
            const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);  // radians
            way = world::v3(-std::sin(look.z) * std::cos(look.x), std::cos(look.z) * std::cos(look.x), std::sin(look.x));
        }
        light(world::v3(p.x + way.x * 18.f, p.y + way.y * 18.f, p.z + 2.f + std::max(0.f, way.z) * 18.f), 14.f);
    }
}

void signal(ULONGLONG now) {
    if (g_arrows == Btn::None) return;
    static ULONGLONG toldAt = 0;
    static int told = -1;
    const bool flip = now / 450 % 2 != 0;
    const bool left = g_arrows == Btn::ArrowLeft || g_arrows == Btn::ArrowBoth || (g_arrows == Btn::ArrowWarn && flip);
    const bool right = g_arrows == Btn::ArrowRight || g_arrows == Btn::ArrowBoth || (g_arrows == Btn::ArrowWarn && !flip);
    if (told == (left ? 1 : 0) + (right ? 2 : 0) && now - toldAt < 1000) return;  // again every second: the game may put them out
    told = (left ? 1 : 0) + (right ? 2 : 0), toldAt = now;
    VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(g_car, TRUE, left);
    VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(g_car, FALSE, right);
}

int mph(Entity e) { return static_cast<int>(ENTITY::GET_ENTITY_SPEED(e) * 2.23694f + 0.5f); }

// The nearest car in a narrow cone ahead or behind.
void readRadar(ULONGLONG now) {
    static ULONGLONG at = 0;
    if (!g_radar || g_locked || now - at < 200) return;
    at = now;
    const Vector3 p = world::at(g_car), f = ENTITY::GET_ENTITY_FORWARD_VECTOR(g_car);
    const float way = g_rear ? -1.f : 1.f;
    float nearest = 1e6f;
    g_target = -1;
    for (const Vehicle& v : traffic::vehicles()) {
        if (v == g_car || !world::there(v)) continue;
        const Vector3 q = world::at(v);
        const float dx = q.x - p.x, dy = q.y - p.y, along = way * (dx * f.x + dy * f.y), side = std::fabs(dx * f.y - dy * f.x);
        if (along < 3.f || along > nearest || side > 2.f + 0.08f * along || std::fabs(q.z - p.z) > 6.f) continue;
        nearest = along, g_target = mph(v);
    }
    g_fastest = std::max(g_fastest, g_target);
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (!isUp && !wasDown && g_driving && !nm::isOpen()) {
        for (int i = 0; i < 12; ++i)
            if (key == static_cast<DWORD>(kRowKeys[i])) g_pressed |= 1u << i;
        if (key == kPageKey) g_pressed |= 1u << 12;
    }
    for (TapHold* k : {&g_lightsKey, &g_sirenKey, &g_toneKey}) {
        if (key != k->key) continue;
        if (isUp) k->released = true;
        else if (!wasDown && g_driving && !nm::isOpen()) k->pressed = true;
    }
}

const wchar_t* kStageNames[kStages] = {L"Stage1", L"Stage2", L"Stage3"};

}  // namespace

void init(HMODULE module) {
    const std::wstring ini = duty::modsFile(L"LeonidaFR.ini");
    for (int i = 0; i < kStages; ++i) {
        const int p = static_cast<int>(GetPrivateProfileIntW(L"LightPatterns", kStageNames[i], g_pattern[i], ini.c_str()));
        if (p >= 1 && p <= kPatterns) g_pattern[i] = p;
    }
    const int tone = static_cast<int>(GetPrivateProfileIntW(L"Siren", L"Tone", GetPrivateProfileIntW(L"Siren", L"Phaser", 0, ini.c_str()), ini.c_str()));
    if (tone >= 0 && tone <= kAuto) g_tone = tone;
    const int bright = static_cast<int>(GetPrivateProfileIntW(L"SceneLights", L"Brightness", g_bright, ini.c_str()));
    if (bright >= 0 && bright < static_cast<int>(std::size(g_brightness))) g_bright = bright;
    keyboardHandlerRegister(onKey);
    hookSiren(module);
    if (!g_sirenUpdate) g_tone = 0;
}
void shutdown() {
    keyboardHandlerUnregister(onKey);
    for (int i = 0; i < 100 && g_inUpdate; ++i) Sleep(1);  // the host took the hook away; the game may still be in it
}

void soundOn(Vehicle v, int step) {
    if (step == 0) setSirenState(v, 0), VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, FALSE);
    else if (step == 1) VEHICLE::_0x1B9107B9A2DDFF65(v, TRUE);
    else setSirenState(v, g_pattern[kStages - 1]);
}

void off(Vehicle v) { setSirenState(v, 0), VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, TRUE); }

int tone() { return g_tone; }
bool setTone(int t) {
    if (t && !g_sirenUpdate) return false;
    g_tone = t;
    WritePrivateProfileStringW(L"Siren", L"Tone", std::to_wstring(t).c_str(), duty::modsFile(L"LeonidaFR.ini").c_str());
    duty::log("els: siren %s", kTones[t]);
    return true;
}

int brightness() { return g_bright; }
void setBrightness(int b) {
    g_bright = b;
    WritePrivateProfileStringW(L"SceneLights", L"Brightness", std::to_wstring(b).c_str(), duty::modsFile(L"LeonidaFR.ini").c_str());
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
        g_car = Vehicle{}, g_stage = 0, g_siren = g_burst = g_driving = g_sounding = false, g_start = Start::None, g_scene = 0, g_arrows = Btn::None;

    if (v.valid() && (!g_driving || v != g_car)) enterCar(v);
    else if (!v.valid() && g_driving) {
        g_driving = g_burst = false;
        apply("left the car");  // lights stay on, siren quiet until the player is back
    }
    if (g_car.valid()) {
        if (g_start != Start::None) startSiren();  // the lights are off and on by our own doing meanwhile
        else watchCar();
        shine(), signal(now);
    }

    const TapHold::Did lights = g_lightsKey.tick(now), siren = g_sirenKey.tick(now), tone = g_toneKey.tick(now);
    const unsigned pressed = g_pressed.exchange(0);
    if (!g_driving) return void(g_phaser = false);
    for (const TapHold* k : {&g_lightsKey, &g_sirenKey, &g_toneKey}) blockGameKey(static_cast<int>(k->key));
    for (const int k : kRowKeys) blockGameKey(k);
    blockGameKey(kPageKey);

    if (lights == TapHold::Did::Tap) setStage(g_stage % kStages + 1, "next stage");
    else if (lights == TapHold::Did::Hold && g_stage) setStage(0, "lights off");
    if (siren == TapHold::Did::Tap) g_siren = !(g_siren && g_stage == kStages), g_stage = kStages, apply("siren key");
    else if (siren == TapHold::Did::Hold) burst(now);
    if (tone == TapHold::Did::Tap && !setTone(g_tone == kPhaser ? 0 : kPhaser)) showNotification("Only the wail works in this game version");
    for (int i = 0; i < 12; ++i)
        if (pressed >> i & 1u) press(static_cast<Btn>(g_radar && i < 4 ? static_cast<int>(Btn::Front) + i : static_cast<int>(Btn::Man) + i), now);
    if (pressed >> 12 & 1u) g_radar = !g_radar;

    const ULONGLONG sounding = now - g_soundAt;
    g_phaser = g_sounding && sounding > kPhaserAfterMs && (g_tone == kPhaser || (g_tone == kAuto && sounding % (kAutoWailMs + kAutoPhaserMs) >= kAutoWailMs));
    readRadar(now);

    static Btn under = Btn::None;
    const auto held = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    if (g_burst && now > g_burstUntil && !held(static_cast<int>(g_sirenKey.key)) && !(held('1') && !g_radar) && under != Btn::Man) g_burst = false, apply("burst over");
    if (nm::isOpen()) return void(under = Btn::None);
    hud::Els e;
    e.stage = g_stage, e.siren = g_siren && g_stage == kStages, e.manual = g_burst;
    e.tone = g_tone == kAuto ? Btn::Auto : g_tone == kPhaser ? Btn::Phaser : Btn::Wail, e.now = g_phaser ? Btn::Phaser : Btn::Wail;
    e.scene = g_scene, e.arrows = g_arrows, e.radar = g_radar, e.rear = g_rear, e.locked = g_locked;
    e.target = g_target, e.fastest = g_fastest;
    if (g_radar) e.own = mph(g_car);
    bool click = false;
    under = hud::elsPanel(e, now, &click);
    if (click) press(under, now);
}

}  // namespace els
