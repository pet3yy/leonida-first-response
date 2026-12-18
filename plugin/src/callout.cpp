#include "callout.h"

#include "duty.h"
#include "els.h"
#include "hash64.h"
#include "hud.h"
#include "neonmenu.h"
#include "pointer.h"
#include "radio.h"
#include "traffic.h"
#include "uniform.h"
#include "world.h"

#include <algorithm>
#include <random>
#include <vector>

namespace callout {
namespace {

using namespace world;

struct Place {
    const char *name, *district;
    float x, y;
};
const Place kPlaces[] = {
#include "places.inc"
};

constexpr int kUnits = 6;                 // patrol cars, two officers in each
constexpr ULONGLONG kUnitEveryMs = 4000;  // from one being sent to the next
constexpr float kSetUpAt = 140.f;         // metres from the place: far enough not to see people appear
constexpr uint32_t kServicePistol = 0x63701876;
constexpr uint32_t kShooterWeapons[] = {0xA13BCF8E, 0x3B209582, 0xE33BF980};  // assault rifle, SMG, shotgun (ViceHook's weapon list)
constexpr uint32_t kOfficerWeapons[2] = {0x298D4E30, kServicePistol};         // the driver's patrol rifle
const char* const kShooterModels[] = {"a_m_x_aa_genpop_casual_mixed_mid_00", "a_m_x_aa_daywear_casual_mixed_mid_00", "a_m_x_aa_genpoptowners_casual_mixed_low_00"};

enum class Phase { None, Offered, Responding, Scene, Over };
Phase g_phase = Phase::None;
ULONGLONG g_since = 0, g_retryAt = 0;
const Place* g_place = nullptr;
Vector3 g_spot;  // the place; once there, the street by it
int g_marker = 0, g_told = 0, g_tries = 0, g_done = 0;
volatile bool g_yPressed = false;
std::mt19937 g_rng;

struct Shooter {
    Ped ped, target;
    int marker = 0;
    bool down = false;
    ULONGLONG lookAt = 0;  // when to look for a target again
};
std::vector<Shooter> g_shooters;

struct Unit {
    Vehicle car;
    Ped cops[2];
    duty::PatrolCar kind;
    bool arrived = false;
    int dressed = 0;  // how many of its starting steps are done
    ULONGLONG since = 0, movedAt = 0, orderAt = 0;
};
std::vector<Unit> g_units;
int g_sent = 0;
ULONGLONG g_nextUnitAt = 0;

int roll(int n) { return std::uniform_int_distribution<int>(0, n - 1)(g_rng); }
void dispatch(const std::string& line, radio::Clip c = radio::Clip::Talk) { radio::play(c), hud::say("DISPATCH", line); }

void phase(Phase p, const char* why) {
    static const char* const kNames[] = {"none", "offered", "responding", "scene", "over"};
    g_phase = p, g_since = GetTickCount64();
    duty::log("callout: %s (%s)", kNames[static_cast<int>(p)], why);
}

// ---- the route ----

// The waypoint on the map, which the game draws a route to. Native from ragetools/vi-natives; ViceHook has it unnamed.
Vector3 g_routeTo;
void setRoute(Vector3 to) { g_routeTo = to, TASK::_0x43D5F41AED047FF0(to.x, to.y, to.z, 0); }
void clearRoute() {  // only ours: the player may have set their own since
    if (HUD::IS_WAYPOINT_ACTIVE() && apart(MAP::_GET_WAYPOINT_COORDS(), g_routeTo) < 40.f) HUD::SET_WAYPOINT_OFF();
}
void dropMarker() {
    if (g_marker) mapMarkerRemove(g_marker);
    g_marker = 0;
}

// The game's own police radio, with its dispatcher and the real place. Natives from ragetools/vi-natives, whose notes
// call them likely, not certain: what they answer goes to the log.
void gameRadio(Vector3 p) {
    constexpr Hash kAssault = 0x0BADC882;  // joaat("crime_assault"), which the game's scripts pass to these
    AUDIO::_0x363CA2A4A1B8B6E3(TRUE);
    const BOOL incident = AUDIO::_0xD9C01B4B8F539DCA(me(), p, static_cast<int>(kAssault), 5);
    const BOOL location = AUDIO::_0x6BB578E4FC89D874(p);
    duty::log("callout: the game's police radio: incident %d, location %d", incident, location);
}

// ---- the scene ----

void release() {
    dropMarker();
    for (Shooter& s : g_shooters) {
        if (s.marker) mapMarkerRemove(s.marker);
        if (s.down) letGo(s.ped);
        else remove(s.ped);
    }
    for (Unit& u : g_units) {
        for (Ped& c : u.cops) {
            if (there(c)) obey(c, false);
            letGo(c);
        }
        letGo(u.car);
    }
    g_shooters.clear(), g_units.clear();
}

bool setUp() {
    Vector3 street;
    float heading;
    if (!road(g_spot, 130.f, &street, &heading)) return false;
    g_spot = street;
    const int count = 1 + roll(3);
    const float fx = -std::sin(heading), fy = std::cos(heading);
    for (int i = 0; i < count; ++i) {
        const float on = 9.f * static_cast<float>(i) - 6.f;
        Vector3 p = v3(street.x + fx * on + fy * 7.f, street.y + fy * on - fx * 7.f, street.z);
        alignas(16) Vector3 safe{};
        if (PATHFIND::GET_SAFE_COORD_FOR_PED(p, TRUE, reinterpret_cast<Any>(&safe), 0) && apart(safe, p) < 25.f && std::fabs(safe.z - p.z) < 5.f) p = safe;
        Shooter s;
        const char* model = kShooterModels[(i + roll(3)) % 3];
        if (!spawnPed(vm::name64(model), v3(p.x, p.y, p.z + 1.f), 0.f, &s.ped)) {
            duty::log("callout: no shooter from %s (ViceHook.log says why)", model);
            continue;
        }
        keep(s.ped), obey(s.ped, true);
        for (const int attribute : {6, 7, 43, 107}) PED::SET_PED_COMBAT_ATTRIBUTES(s.ped, attribute, TRUE);  // best weapon, always fights, never flees, endless clips
        PED::SET_PED_ACCURACY(s.ped, 22);
        if (!giveWeapon(s.ped, kShooterWeapons[roll(3)])) giveWeapon(s.ped, kServicePistol);
        s.marker = mapMarkerAddForEntity(s.ped, VH_MARKER_OBJECTIVE);
        g_shooters.push_back(s);
    }
    duty::log("callout: street at %.0f %.0f %.0f, %d of %d shooters", street.x, street.y, street.z, static_cast<int>(g_shooters.size()), count);
    return !g_shooters.empty();
}

bool isShooter(const Entity& e) {
    return std::any_of(g_shooters.begin(), g_shooters.end(), [&](const Shooter& s) { return s.ped == e; });
}
bool isCop(const Entity& e) {
    return std::any_of(g_units.begin(), g_units.end(), [&](const Unit& u) { return u.cops[0] == e || u.cops[1] == e; });
}

// Whoever the shooter goes for: police in reach first, then whoever else is close.
Ped victim(const Shooter& s) {
    Ped best;
    float bestAt = 70.f;
    const auto consider = [&](const Ped& p, float reach) {
        if (!there(p) || down(p)) return;
        const float d = apart(p, s.ped);
        if (d < bestAt && d < reach) best = p, bestAt = d;
    };
    consider(me(), 60.f);
    for (const Unit& u : g_units)
        for (const Ped& c : u.cops) consider(c, 60.f);
    if (best.valid()) return best;
    for (const Ped& p : traffic::people(at(s.ped)))
        if (!isShooter(p) && p != me() && !isCop(p)) consider(p, 45.f);
    return best;
}

int tickShooters(ULONGLONG now) {
    int left = 0;
    for (Shooter& s : g_shooters) {
        if (s.down) continue;
        if (!there(s.ped) || down(s.ped)) {
            s.down = true;
            if (s.marker) mapMarkerRemove(s.marker), s.marker = 0;
            duty::log("callout: a shooter is down");
            continue;
        }
        ++left;
        if (now < s.lookAt) continue;
        s.lookAt = now + 1200 + static_cast<ULONGLONG>(roll(500));
        const Ped t = victim(s);
        if (!t.valid()) continue;
        if (t != s.target || !PED::IS_PED_IN_COMBAT(s.ped, Entity{})) s.target = t, TASK::TASK_COMBAT_PED(s.ped, t, 0, 16, 0, 0);
    }
    return left;
}

// ---- the police response ----

void sendUnit(ULONGLONG now) {
    g_nextUnitAt = now + kUnitEveryMs;
    const int n = g_sent++;
    Vector3 from;
    float heading = 0.f;
    bool found = false;
    for (int i = 0; i < 8 && !found; ++i) {  // around the place, each from another side
        const float a = 0.7854f * static_cast<float>((n * 3 + i) % 8), r = 170.f;
        found = road(v3(g_spot.x + r * std::cos(a), g_spot.y + r * std::sin(a), g_spot.z), 70.f, &from, &heading) && apart(from, g_spot) > 90.f && apart(from, at(me())) > 60.f;
    }
    if (!found) return duty::log("callout: no road for unit %d", n + 1);
    const std::string force = duty::stations()[static_cast<size_t>(duty::station())].code;
    const std::vector<duty::PatrolCar> cars = duty::patrolCars(duty::station());
    Unit u;
    u.kind = cars[static_cast<size_t>(n) % cars.size()];
    if (!duty::spawnPoliceCar(u.kind, from, heading, &u.car, false)) return;
    for (int i = 0; i < 2; ++i) {
        if (!spawnPed(vm::name64("s_m_x_" + force + "_" + uniform::kinds(force)[0].suffix + "_00"), v3(from.x, from.y, from.z + 2.5f), 0.f, &u.cops[i])) continue;
        keep(u.cops[i]), obey(u.cops[i], true);
        PED::SET_PED_INTO_VEHICLE(u.cops[i], u.car, i - 1);
        giveWeapon(u.cops[i], kOfficerWeapons[i]);
        PED::SET_PED_ACCURACY(u.cops[i], 30);
    }
    if (!there(u.cops[0])) {
        remove(u.cops[1]), remove(u.car);
        return duty::log("callout: no driver for unit %d", n + 1);
    }
    VEHICLE::SET_VEHICLE_ENGINE_ON(u.car, TRUE, TRUE, FALSE);
    drive(u.cops[0], u.car, g_spot, 20.f, kNoRedLights, 18.f);
    u.since = u.movedAt = GetTickCount64();
    g_units.push_back(u);
    duty::log("callout: unit %d, %s, from %.0f m", n + 1, u.kind.name, apart(from, g_spot));
}

// Siren, lights and markings go on in steps with pauses, so nothing else has to wait for them.
void dressUp(Unit& u, ULONGLONG now) {
    static const ULONGLONG kAt[] = {300, 700, 900, 1250, 2200};
    if (u.dressed >= 5 || now - u.since < kAt[u.dressed]) return;
    switch (u.dressed++) {
        case 0: els::soundOn(u.car, 0); break;
        case 1: duty::dressPoliceCar(u.car, u.kind); break;
        case 2: els::soundOn(u.car, 1); break;
        case 3: els::soundOn(u.car, 2); break;
        default: duty::dressPoliceCar(u.car, u.kind); break;  // the kit may have put its own markings back
    }
}

const Shooter* nearestShooter(Ped p) {
    const Shooter* best = nullptr;
    float bestAt = 1e6f;
    for (const Shooter& s : g_shooters)
        if (!s.down && there(s.ped) && apart(s.ped, p) < bestAt) best = &s, bestAt = apart(s.ped, p);
    return best;
}

void tickUnits(ULONGLONG now) {
    static bool announced = false;
    if (g_units.empty()) announced = false;
    if (g_phase == Phase::Scene && g_sent < kUnits && now > g_nextUnitAt) sendUnit(now);
    for (Unit& u : g_units) {
        if (!there(u.car)) continue;
        dressUp(u, now);
        if (!u.arrived) {
            const float left = apart(at(u.car), g_spot);
            if (ENTITY::GET_ENTITY_SPEED(u.car) > 1.5f) u.movedAt = now;
            const bool stuck = now - u.movedAt > 6000;  // the cars ahead of it block the street: the rest on foot
            if (left > 30.f && !stuck && now - u.since < 60000 && !down(u.cops[0])) continue;
            u.arrived = true;
            VEHICLE::BRING_VEHICLE_TO_HALT(u.car, 6.f, 3, FALSE, FALSE);
            VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(u.car, TRUE);  // the lights stay on
            for (const Ped& c : u.cops)
                if (there(c) && !down(c)) TASK::TASK_LEAVE_VEHICLE(c, u.car, 0, Entity{}, 0, 0);
            u.orderAt = now + 1800;
            duty::log("callout: a unit stopped %.0f m away%s", left, stuck ? ", stuck" : "");
            if (!announced) announced = true, radio::play(radio::Clip::Key), hud::say("RADIO", "Units on scene, moving in.");
            continue;
        }
        if (now < u.orderAt) continue;
        u.orderAt = now + 2000;
        for (const Ped& c : u.cops) {
            if (!there(c) || down(c) || seatedIn(c, u.car)) continue;
            const Shooter* s = nearestShooter(c);
            if (s && !PED::IS_PED_IN_COMBAT(c, Entity{})) TASK::TASK_COMBAT_PED(c, s->ped, 0, 16, 0, 0);
        }
    }
}

// ---- from the call to the end ----

void accept() {
    hud::clearCard();
    hud::say("YOU", "Show me responding, code 3.");
    radio::play(radio::Clip::Key);
    setRoute(g_spot);
    g_marker = mapMarkerAdd(g_spot, VH_MARKER_OBJECTIVE);
    const Ped p = me();
    if (!WEAPON::HAS_PED_GOT_WEAPON(p, kServicePistol, 0, FALSE)) duty::log("callout: service pistol given: %d", giveWeapon(p, kServicePistol));
    g_told = g_tries = 0;
    phase(Phase::Responding, g_place->name);
}

void tickResponding(ULONGLONG now) {
    const ULONGLONG passed = now - g_since;
    if (g_told == 0 && passed > 2000) ++g_told, duty::log("callout: route set: %d", HUD::IS_WAYPOINT_ACTIVE());
    if (g_told == 1 && passed > 4500) ++g_told, dispatch("All units, shots still being fired at " + std::string(g_place->name) + ". Every available car is on the way.");
    const float left = apart(at(me()), g_spot);
    pointer::mark(g_spot, "ACTIVE SHOOTER");
    if (left > kSetUpAt || now < g_retryAt) return;
    g_retryAt = now + 500;
    if (setUp()) {
        dropMarker();  // the shooters have their own
        g_sent = 0, g_nextUnitAt = 0;
        dispatch("You're close. Witnesses report " + std::string(g_shooters.size() == 1 ? "at least one shooter" : "more than one shooter") + ". Use caution.");
        phase(Phase::Scene, "set up");
    } else if (++g_tries > 40 || left < 25.f) {
        dispatch("All units, stand down. The call was a false alarm.");
        cancel("no street found there");
    }
}

void secure() {
    int lost = 0, sent = 0;
    for (const Unit& u : g_units)
        for (const Ped& c : u.cops)
            if (there(c)) {
                ++sent, lost += down(c);
                if (!down(c) && !seatedIn(c, u.car)) TASK::CLEAR_PED_TASKS(c, TRUE, FALSE);
            }
    clearRoute();
    ++g_done;
    dispatch("Copy, all suspects down. Scene is secure. Good work.");
    hud::card("SCENE SECURE", {{"Shooters stopped", std::to_string(g_shooters.size())}, {"Officers on scene", std::to_string(sent + 1)}, {"Officers lost", std::to_string(lost), lost > 0}});
    phase(Phase::Over, "all shooters down");
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (key == 'Y' && !isUp && !wasDown) g_yPressed = true;
}

}  // namespace

void init() {
    g_rng.seed(static_cast<unsigned>(GetTickCount64()));
    radio::init();
    keyboardHandlerRegister(onKey);
}
void shutdown() { keyboardHandlerUnregister(onKey); }

bool offered() { return g_phase == Phase::Offered; }
bool running() { return g_phase != Phase::None && g_phase != Phase::Over; }

void summon() {
    if (running()) return showNotification("You're already on a callout");
    release();
    const Vector3 my = at(me());
    const auto far_ = [&](const Place& p) { return std::hypot(p.x - my.x, p.y - my.y); };
    std::vector<const Place*> close;
    const Place* nearest = nullptr;
    for (const Place& p : kPlaces) {
        const float d = far_(p);
        if (d < 300.f || &p == g_place) continue;  // not on top of the player, and not the last one again
        if (d < 1500.f) close.push_back(&p);
        if (!nearest || d < far_(*nearest)) nearest = &p;
    }
    g_place = close.empty() ? nearest : close[static_cast<size_t>(roll(static_cast<int>(close.size())))];
    g_spot = v3(g_place->x, g_place->y, 5.f);
    g_yPressed = false;
    char away[32];
    snprintf(away, sizeof(away), "%.1f km", far_(*g_place) / 1000.f);
    hud::card("CALLOUT: ACTIVE SHOOTER", {{"Place", g_place->name}, {"District", g_place->district}, {"Distance", away}, {"Response", "CODE 3", true}});
    dispatch("All units, active shooter at " + std::string(g_place->name) + ", " + g_place->district + ".", radio::Clip::Call);
    gameRadio(g_spot);
    phase(Phase::Offered, g_place->name);
}

void cancel(const char* why) {
    if (g_phase == Phase::None) return;
    if (g_phase == Phase::Offered) hud::clearCard();
    clearRoute();
    release();
    phase(Phase::None, why);
}

void tick() {
    const bool yes = g_yPressed;
    g_yPressed = false;
    if (g_phase == Phase::None) return;
    if (!duty::onDuty()) return cancel("off duty");
    const ULONGLONG now = GetTickCount64(), passed = now - g_since;
    if (g_phase != Phase::Offered && down(me())) return cancel("the player is down");
    switch (g_phase) {
        case Phase::Offered:
            blockGameKey('Y');
            if (!nm::isOpen()) hud::prompt("Y", "ACCEPT CALLOUT");
            if (yes) accept();
            else if (passed > 15000) dispatch("Copy, another unit will take it."), cancel("not accepted");
            break;
        case Phase::Responding: tickResponding(now); break;
        case Phase::Scene: {
            const int left = tickShooters(now);
            tickUnits(now);
            if (left == 0) return secure();
            if (apart(at(me()), g_spot) > 450.f) return dispatch("Other units have it under control."), cancel("the player left");
            if (const Shooter* s = nearestShooter(me())) pointer::mark(s->ped, "SHOOTER");
            break;
        }
        default:
            tickUnits(now);
            if (passed > 60000 || apart(at(me()), g_spot) > 200.f) release(), phase(Phase::None, "cleared");
            break;
    }
}

std::string takeReport() {
    const int n = g_done;
    g_done = 0;
    return n ? std::to_string(n) + (n == 1 ? " callout" : " callouts") : std::string();
}

}  // namespace callout
