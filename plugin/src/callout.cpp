#include "callout.h"

#include "duty.h"
#include "els.h"
#include "hash64.h"
#include "host.h"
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

constexpr int kFirst = 12;                // patrol cars already there when the player comes, two officers in each
constexpr int kTravelling = 8;            // on the road around the player at a time, on the way there
constexpr int kUnits = 30;                // all of them together, at most: 60 officers
constexpr ULONGLONG kUnitEveryMs = 1500;  // from one being sent to the next
constexpr float kLost = 350.f;            // a car this far from the player is out of sight for good
constexpr float kSetUpAt = 200.f;         // metres from the place: far enough not to see people appear
constexpr float kPoliceAt = 320.f;        // the police already there are made from here on: each car takes about a second
constexpr int kStaying = 3;               // cars whose officers secure the scene afterwards
constexpr uint32_t kServicePistol = 0x63701876;
constexpr uint32_t kShooterRifle = 0xA13BCF8E, kShooterBackup = 0x3B209582;  // assault rifle, SMG (ViceHook's weapon list)
constexpr int kShooterHealth = 1500;  // no armour native in the SDK: plenty of health stands in for body armour
constexpr float kShooterReach = 130.f;  // how far off they go for police: as far as the furthest of the cars already there
constexpr uint32_t kOfficerWeapons[2] = {0x298D4E30, kServicePistol};         // the driver's patrol rifle
const char* const kShooterModels[] = {"g_m_m_guardia_00", "g_m_m_coa_cartel_00", "g_m_m_guardia_grd_00", "g_m_m_guardia_ldr_00"};
const char* const kStreetModel = "a_m_x_aa_criminalcitycrime_casual_mixed_mid_00";  // should the game not give one of those

enum class Phase { None, Offered, Responding, Scene, Over };
Phase g_phase = Phase::None;
ULONGLONG g_since = 0, g_retryAt = 0, g_chatAt = 0;
const Place* g_place = nullptr;
Vector3 g_spot;  // the place; once there, the street by it
int g_call = 0;  // counts the calls: whoever waited for the game sees that the one it worked for is over
enum class SetUp { No, Asked, Done, Failed } g_setUp = SetUp::No;
int g_marker = 0, g_told = 0, g_tries = 0, g_done = 0;
volatile bool g_yPressed = false;
std::mt19937 g_rng;

struct Shooter {
    Ped ped, target;
    int marker = 0;
    bool down = false, hunter = false;  // hunter: goes for the player first
    ULONGLONG lookAt = 0;  // when to look for a target again
};
std::vector<Shooter> g_shooters;

struct Unit {
    Vehicle car;
    Ped cops[2];
    duty::PatrolCar kind;
    bool arrived = false;
    int fits = 1, good = 0;  // looks at the car's kit so far, the last in a row that found it complete
    int dressed = 0;  // how many of the siren's starting steps are done
    ULONGLONG since = 0, movedAt = 0, orderAt = 0;
    Vector3 to;  // where it was told to drive, how fast and when
    float speed = 0.f;
    ULONGLONG toldAt = 0;
    ULONGLONG leaveAt = 0, boardAt = 0, awayAt = 0;  // afterwards: when to go, told to get in, driving off
    bool gone = false;  // taken off the road again
};
std::vector<Unit> g_units;
int g_sent = 0, g_first = 0, g_spots = 0;  // cars sent; of those already there, how many stand and how many spots were tried
bool g_streetKnown = false;
float g_street = 0.f;         // the heading of the street at the scene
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

// Sirens somewhere in the city. Native from ragetools/vi-natives (DISTANT_COP_CAR_SIRENS).
void farSirens(BOOL on) { AUDIO::_0x5228E1BFB8B1B049(on); }

// ---- the scene ----

// Back to the game, with something to do: an officer let go of without a task stands there for good (Dec 18).
void sendOff(Unit& u) {
    if (there(u.car)) els::off(u.car);
    for (Ped& c : u.cops) {
        if (there(c) && !down(c)) {
            if (!there(u.car) || !seatedIn(c, u.car)) TASK::TASK_WANDER_STANDARD(c, 10.f, 10);
            else if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(u.car, -1) == c) TASK::TASK_VEHICLE_DRIVE_WANDER(c, u.car, 14.f, kNormalDriving, FALSE);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(c, FALSE);  // and it keeps that task
        }
        letGo(c);
    }
    letGo(u.car);
    u.gone = true;
}

void release() {
    ++g_call, g_setUp = SetUp::No, g_streetKnown = false;
    dropMarker();
    farSirens(FALSE);
    for (Shooter& s : g_shooters) {
        if (s.marker) mapMarkerRemove(s.marker);
        if (s.down) letGo(s.ped);
        else remove(s.ped);
    }
    for (Unit& u : g_units) sendOff(u);
    g_shooters.clear(), g_units.clear();
}

// The street by the place. Some places have none near (in the water, or deep in a park; The Savannah, Dec 18): then, at
// the LAST try, a street between it and the player, who got here by one.
bool findStreet(bool last) {
    Vector3 p;
    float h = 0.f;
    const Vector3 my = at(me());
    bool found = road(g_spot, 180.f, &p, &h);
    if (!found && last) {
        const float left = std::max(1.f, apart(my, g_spot));
        for (float on = std::min(160.f, left); on > 50.f && !found; on -= 25.f)
            found = road(v3(my.x + (g_spot.x - my.x) * on / left, my.y + (g_spot.y - my.y) * on / left, my.z), 60.f, &p, &h);
    }
    if (!found) return false;
    duty::log("callout: the street is %.0f m from %s%s", apart(p, g_spot), g_place->name, last ? ", on the player's way" : "");
    clearRoute();
    g_spot = p, g_street = h;
    setRoute(g_spot);
    return true;
}

bool setUp() {
    const int call = g_call;
    const Vector3 street = g_spot;
    const float heading = g_street;
    const int count = 6 + roll(3), shift = roll(4);
    const float fx = -std::sin(heading), fy = std::cos(heading);
    for (int i = 0; i < count; ++i) {
        const float on = 12.f * static_cast<float>(i / 2) - 18.f, side = i % 2 ? 7.f : -7.f;  // both sides of the street, between the police cars
        Vector3 p = v3(street.x + fx * on + fy * side, street.y + fy * on - fx * side, street.z);
        alignas(16) Vector3 safe{};
        if (PATHFIND::GET_SAFE_COORD_FOR_PED(p, TRUE, reinterpret_cast<Any>(&safe), 0) && apart(safe, p) < 25.f && std::fabs(safe.z - p.z) < 5.f) p = safe;
        Shooter s;
        const char* model = kShooterModels[(i + shift) % 4];
        const Vector3 drop = v3(p.x, p.y, p.z + 1.f);
        if (!host::spawnPed(vm::name64(model), drop, 0.f, &s.ped) && !host::spawnPed(vm::name64(kStreetModel), drop, 0.f, &s.ped)) {
            duty::log("callout: no shooter from %s (see the lines above, or ViceHook.log)", model);
            continue;
        }
        if (call != g_call) return remove(s.ped), false;
        keep(s.ped), obey(s.ped, true);
        s.hunter = i % 3 == 0;
        for (const int attribute : {0, 6, 7, 43, 107}) PED::SET_PED_COMBAT_ATTRIBUTES(s.ped, attribute, TRUE);  // cover, best weapon, always fights, never flees, endless clips
        PED::SET_PED_ACCURACY(s.ped, 70);
        PED::SET_PED_COMBAT_ABILITY(s.ped, 2);
        const int usual = ENTITY::GET_ENTITY_HEALTH(s.ped);
        ENTITY::SET_ENTITY_MAX_HEALTH(s.ped, kShooterHealth);
        ENTITY::SET_ENTITY_HEALTH(s.ped, kShooterHealth, Entity{}, FALSE, FALSE);
        duty::log("callout: %s, health %d, was %d", model, ENTITY::GET_ENTITY_HEALTH(s.ped), usual);
        if (!host::giveWeapon(s.ped, kShooterRifle) && !host::giveWeapon(s.ped, kShooterBackup)) host::giveWeapon(s.ped, kServicePistol);
        if (call != g_call) return remove(s.ped), false;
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
    float bestAt = kShooterReach;
    const auto consider = [&](const Ped& p, float reach) {
        if (!there(p) || down(p)) return;
        const float d = apart(p, s.ped);
        if (d < bestAt && d < reach) best = p, bestAt = d;
    };
    consider(me(), kShooterReach);
    if (s.hunter && best.valid()) return best;
    for (const Unit& u : g_units)
        for (const Ped& c : u.cops) consider(c, kShooterReach);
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
        // Stays on the one it has: with this many police the nearest keeps changing, and every new order stops the shooting.
        if (there(s.target) && !down(s.target) && apart(s.target, s.ped) < kShooterReach && PED::IS_PED_IN_COMBAT(s.ped, Entity{})) continue;
        const Ped t = victim(s);
        if (t.valid()) s.target = t, TASK::TASK_COMBAT_PED(s.ped, t, 0, 16, 0, 0);
    }
    return left;
}

// ---- the police response ----

// Where a car at FROM drives: the road by the place. The game only knows the roads around the player, so while the place
// is far off, the last known road on the way there. The place itself may be inside a building.
Vector3 roadTo(Vector3 from) {
    Vector3 p;
    float h;
    if (road(g_spot, 180.f, &p, &h)) return p;
    const float left = std::max(1.f, apart(from, g_spot));
    for (float on = left - 120.f; on > 60.f; on -= 120.f)
        if (road(v3(from.x + (g_spot.x - from.x) * on / left, from.y + (g_spot.y - from.y) * on / left, from.z), 80.f, &p, &h)) return p;
    return g_spot;
}
// Tells the car where to go, if that changed since the last time. Slower for the last bit.
void send(Unit& u, ULONGLONG now) {
    u.toldAt = now;
    const Vector3 from = at(u.car), to = roadTo(from);
    const float speed = apart(from, g_spot) > 120.f ? 27.f : 16.f;
    if (speed == u.speed && apart(to, u.to) < 20.f) return;
    u.to = to, u.speed = speed;
    drive(u.cops[0], u.car, to, speed, kRush, 18.f);
}

// A patrol car of the player's agency with its two officers: at the wheel and beside it, or standing by the car.
bool makeUnit(Vector3 from, float heading, bool standing) {
    g_nextUnitAt = GetTickCount64() + kUnitEveryMs;
    const int n = g_sent++, call = g_call;
    const std::string force = duty::stations()[static_cast<size_t>(duty::station())].code;
    const std::vector<duty::PatrolCar> cars = duty::patrolCars(duty::station());
    Unit u;
    u.kind = cars[static_cast<size_t>(n) % cars.size()];
    if (!duty::spawnPoliceCar(u.kind, from, heading, &u.car, false)) return false;
    const float away = apart(from, g_spot) > 1.f ? 3.f / apart(from, g_spot) : 0.f;
    const Vector3 out = v3((from.x - g_spot.x) * away, (from.y - g_spot.y) * away, 0.f);  // the car between them and the shooters
    for (int i = 0; i < 2; ++i) {
        const float side = i ? 0.5f : -0.5f;
        const Vector3 p = standing ? v3(from.x + out.x - out.y * side, from.y + out.y + out.x * side, from.z + 1.f) : v3(from.x, from.y, from.z + 2.5f);
        if (!(n % 3 == 2 && host::spawnPed(vm::name64("s_m_x_aa_armoredswat_00"), p, 0.f, &u.cops[i])) &&  // every third car brings SWAT
            !host::spawnPed(vm::name64("s_m_x_" + force + "_" + uniform::kinds(force)[0].suffix + "_00"), p, 0.f, &u.cops[i])) continue;
        keep(u.cops[i]), obey(u.cops[i], true);
        if (!standing) PED::SET_PED_INTO_VEHICLE(u.cops[i], u.car, i - 1);
        host::giveWeapon(u.cops[i], kOfficerWeapons[i]);
        PED::SET_PED_ACCURACY(u.cops[i], 15);  // they hold the terrorists; the player is to stop them
    }
    if (!there(u.cops[0]) || call != g_call) {
        remove(u.cops[0]), remove(u.cops[1]), remove(u.car);
        return duty::log("callout: no unit %d: %s", n + 1, call != g_call ? "the callout ended" : "no officer"), false;
    }
    VEHICLE::SET_VEHICLE_ENGINE_ON(u.car, TRUE, TRUE, FALSE);
    VEHICLE::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED(u.car, TRUE);  // the light bar goes dark with the engine off
    u.arrived = standing;
    u.since = u.movedAt = GetTickCount64();
    if (!standing) send(u, u.since);
    g_units.push_back(u);
    duty::log("callout: unit %d, %s, %s, %.0f m from it, %.0f m from the player", n + 1, u.kind.name, standing ? "there already" : "on the way", apart(from, g_spot), apart(from, at(me())));
    return true;
}

bool clearOfUnits(Vector3 p, float metres) {
    return std::all_of(g_units.begin(), g_units.end(), [&](const Unit& u) { return !there(u.car) || apart(at(u.car), p) > metres; });
}

// The police who were quicker: across the street on both sides of the shooters, officers behind their cars.
void placeFirst() {
    const int i = g_spots++;
    const float on = (i % 2 ? -1.f : 1.f) * (30.f + 14.f * static_cast<float>(i / 2));
    const float side = i % 2 ? 1.5f : -1.5f, fx = -std::sin(g_street), fy = std::cos(g_street);
    Vector3 p = v3(g_spot.x + fx * on + fy * side, g_spot.y + fy * on - fx * side, g_spot.z), lane;
    float h = g_street;
    if (road(p, 18.f, &lane, &h)) p = lane;  // the street may bend
    else if (i >= 4) return;                 // further off it may have bent away: this could be inside a building
    else h = g_street;
    if (!clearOfUnits(p, 8.f) || apart(p, at(me())) < 45.f) return;  // not out of nowhere beside the player
    g_first += makeUnit(p, h + (i % 2 ? 0.9f : -0.9f), true);
}

// Another one on the road near the player, heading there too: from behind to overtake, from the side streets, or far
// ahead. Never close by in view, where it would appear out of nowhere.
void sendOnTheWay() {
    static const struct { float turn, metres; } kFrom[] = {{3.1f, 120.f}, {0.7f, 210.f}, {-2.5f, 130.f}, {-0.7f, 210.f}, {2.5f, 130.f}, {0.f, 250.f}, {1.6f, 160.f}, {-1.6f, 160.f}};
    const Vector3 my = at(me());
    const float yaw = CAM::GET_GAMEPLAY_CAM_ROT(2).z, there_ = std::atan2(g_spot.y - my.y, g_spot.x - my.x);
    for (int i = 0; i < 8; ++i) {
        const auto& f = kFrom[(g_sent + i) % 8];
        Vector3 p;
        float h;
        if (!road(v3(my.x + f.metres * std::cos(there_ + f.turn), my.y + f.metres * std::sin(there_ + f.turn), my.z), 60.f, &p, &h)) continue;
        const float d = apart(p, my), ahead = d > 1.f ? (-(p.x - my.x) * std::sin(yaw) + (p.y - my.y) * std::cos(yaw)) / d : 1.f;
        if (d < 80.f || (ahead > 0.5f && d < 170.f) || apart(p, g_spot) < 100.f || !clearOfUnits(p, 20.f)) continue;
        if (-std::sin(h) * (g_spot.x - p.x) + std::cos(h) * (g_spot.y - p.y) < 0.f) h += 3.14159265f;  // facing the way it goes
        makeUnit(p, h, false);
        return;
    }
    g_nextUnitAt = GetTickCount64() + 1000;
    duty::log("callout: no road for another unit now");
}

// Kit, markings, lights and siren go on in steps with pauses, so nothing else has to wait for them.
void dressUp(Unit& u, ULONGLONG now) {
    if (u.good < 2 && u.fits < 16 && now - u.since >= 300ull * static_cast<ULONGLONG>(u.fits)) {
        u.good = duty::fitPoliceCar(u.car, u.kind, u.fits++) ? u.good + 1 : 0;
        if (u.good == 2 || u.fits == 16) duty::logPoliceCar(u.car, u.kind);
    }
    static const ULONGLONG kAt[] = {300, 900, 1250, 2200};
    if (u.dressed >= 4 || now - u.since < kAt[u.dressed]) return;
    if (u.dressed < 3) return els::soundOn(u.car, u.dressed++);
    ++u.dressed;
    if (u.arrived) VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(u.car, TRUE);  // parked: the lights stay on
    duty::log("callout: a unit's lights: %d, siren: %d", VEHICLE::IS_VEHICLE_SIREN_ON(u.car), VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(u.car));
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
    const Vector3 my = at(me());
    for (Unit& u : g_units) {
        if (!there(u.car)) { u.gone = !there(u.cops[0]) && !there(u.cops[1]); continue; }
        dressUp(u, now);
        if (!u.arrived) {
            const float left = apart(at(u.car), g_spot), off = apart(at(u.car), my);
            if (ENTITY::GET_ENTITY_SPEED(u.car) > 1.5f) u.movedAt = now;
            const bool stuck = now - u.movedAt > 7000;
            if (off > kLost || (stuck && left > 90.f && off > 70.f)) {  // left behind or far ahead: another one takes its place
                duty::log("callout: a unit taken off the road, %.0f m from the player, %.0f m to go%s", off, left, stuck ? ", stuck" : "");
                remove(u.cops[0]), remove(u.cops[1]), remove(u.car);
                u.gone = true;
                continue;
            }
            if (stuck && left > 90.f && !down(u.cops[0])) {  // in sight: try again
                u.movedAt = now, u.speed = 0.f;
                send(u, now);
                continue;
            }
            if (now - u.toldAt > 3000 && !down(u.cops[0])) send(u, now);
            if (left > 35.f && !stuck && !down(u.cops[0])) continue;  // stuck near the scene: the cars there block the street, so the rest on foot
            u.arrived = true;
            VEHICLE::BRING_VEHICLE_TO_HALT(u.car, 6.f, 3, FALSE, FALSE);
            VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(u.car, TRUE);  // the lights stay on
            for (const Ped& c : u.cops)
                if (there(c) && !down(c)) TASK::TASK_LEAVE_VEHICLE(c, u.car, 0, Entity{}, 0, 0);
            u.orderAt = now + 1800;
            duty::log("callout: a unit stopped %.0f m away%s", left, stuck ? ", stuck" : "");
            if (!announced) announced = true, radio::play(radio::Clip::Key), hud::say("RADIO", "More units on scene, moving in.");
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
    g_units.erase(std::remove_if(g_units.begin(), g_units.end(), [](const Unit& u) { return u.gone; }), g_units.end());
}

// When it is over: back into the car and away. Until a car's turn comes its officers walk about.
void tickLeaving(ULONGLONG now) {
    for (Unit& u : g_units) {
        Ped crew[2];
        int n = 0;
        for (const Ped& c : u.cops)
            if (there(c) && !down(c)) crew[n++] = c;
        if (!n || !there(u.car) || (ENTITY::IS_ENTITY_DEAD(u.car) && !seatedIn(crew[0], u.car))) { sendOff(u); continue; }  // a wreck: they go on foot
        if (now < u.leaveAt) continue;  // 0 for the ones still on the road: they leave at once
        bool in = true;
        for (int i = 0; i < n; ++i) in = in && seatedIn(crew[i], u.car);
        if (!u.boardAt) {
            u.boardAt = now;
            for (int i = 0; i < n; ++i)
                if (!seatedIn(crew[i], u.car)) TASK::TASK_ENTER_VEHICLE(crew[i], u.car, 20000, i - 1, 1.f, 1);
        } else if (!u.awayAt) {
            if (!in && now - u.boardAt < 25000) continue;
            for (int i = 0; i < n; ++i)  // couldn't get there
                if (!seatedIn(crew[i], u.car)) PED::SET_PED_INTO_VEHICLE(crew[i], u.car, i - 1);
            if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(u.car, -1) != crew[0]) PED::SET_PED_INTO_VEHICLE(crew[0], u.car, -1);
            els::off(u.car);
            TASK::TASK_VEHICLE_DRIVE_WANDER(crew[0], u.car, 14.f, kNormalDriving, FALSE);
            u.awayAt = now;
            duty::log("callout: a unit leaves, %s", in ? "got in by themselves" : "put in the car");
        } else if (now - u.awayAt > 40000 || apart(at(u.car), at(me())) > 150.f) sendOff(u);
    }
    g_units.erase(std::remove_if(g_units.begin(), g_units.end(), [](const Unit& u) { return u.gone; }), g_units.end());
}

// The other units on the radio, while the player drives there.
void chatter(ULONGLONG now) {
    static const struct { const char *who, *line; } kLines[] = {
        {"UNIT 12", "Unit 12, en route, two minutes out."}, {"UNIT 7", "Unit 7, show me going too."}, {"UNIT 21", "Shots fired! We're taking fire here!"},
        {"UNIT 4", "Unit 4, coming in from the other side."}, {"UNIT 21", "We need more units, now!"}, {"UNIT 15", "Unit 15, almost there."}};
    if (now < g_chatAt) return;
    const auto& l = kLines[g_told++ % 6];
    g_chatAt = now + 8000 + static_cast<ULONGLONG>(roll(5000));
    radio::play(radio::Clip::Key), hud::say(l.who, l.line);
}

// ---- from the call to the end ----

void accept() {
    hud::clearCard();
    hud::say("YOU", "Show me responding, code 99.");
    radio::play(radio::Clip::Key);
    setRoute(g_spot);
    g_marker = mapMarkerAdd(g_spot, VH_MARKER_OBJECTIVE);
    const Ped p = me();
    if (!WEAPON::HAS_PED_GOT_WEAPON(p, kServicePistol, 0, FALSE)) duty::log("callout: service pistol given: %d", host::giveWeapon(p, kServicePistol));
    g_told = g_tries = g_sent = g_first = g_spots = 0;
    g_nextUnitAt = 0, g_chatAt = GetTickCount64() + 11000;
    farSirens(TRUE);
    phase(Phase::Responding, g_place->name);
}

void tickResponding(ULONGLONG now) {
    static bool routeLogged = false, told = false;
    const ULONGLONG passed = now - g_since;
    if (passed < 1000) routeLogged = told = false;
    if (!routeLogged && passed > 2000) routeLogged = true, duty::log("callout: route set: %d", HUD::IS_WAYPOINT_ACTIVE());
    if (!told && passed > 4500) told = true, dispatch("Code 99, all units. Terrorist attack still in progress at " + std::string(g_place->name) + ". Every available car and SWAT are on the way.");
    chatter(now);
    tickUnits(now);
    const float left = apart(at(me()), g_spot);
    pointer::mark(g_spot, "TERRORIST ATTACK");
    if (left > 2.f * kSetUpAt || now < g_retryAt) return;
    g_retryAt = now + 500;
    if (!g_streetKnown) {
        if (left < kSetUpAt) ++g_tries;
        if (!findStreet(g_tries > 4)) {
            if (g_tries > 60) dispatch("All units, stand down. The call was a false alarm."), cancel("no street found, nor on the player's way");
            return;
        }
        g_streetKnown = true;
        dropMarker();
        g_marker = mapMarkerAdd(g_spot, VH_MARKER_OBJECTIVE);
        for (Unit& u : g_units)
            if (!u.arrived && there(u.car) && there(u.cops[0])) send(u, now);
        return;
    }
    if (left > kSetUpAt) return;
    if (g_setUp == SetUp::No) g_setUp = SetUp::Asked;
    else if (g_setUp == SetUp::Done) {
        dropMarker();  // the shooters have their own
        dispatch("You're close. Officers on scene report " + std::string(g_shooters.size() == 1 ? "at least one terrorist" : "several terrorists") + ", heavily armed. Use extreme caution.");
        phase(Phase::Scene, "set up");
    } else if (g_setUp == SetUp::Failed) dispatch("All units, stand down. The call was a false alarm."), cancel("the game made no shooters");
}

void secure() {
    int lost = 0, sent = 0;
    for (const Unit& u : g_units)
        for (const Ped& c : u.cops)
            if (there(c)) {
                ++sent, lost += down(c);
                if (!down(c) && !seatedIn(c, u.car)) TASK::CLEAR_PED_TASKS(c, TRUE, FALSE), TASK::TASK_WANDER_IN_AREA(c, at(c), 15.f, 3.f, 4.f, TRUE);
            }
    // The cars furthest out leave first, they block the others. The closest few stay two minutes more.
    std::vector<Unit*> order;
    for (Unit& u : g_units)
        if (u.arrived && there(u.car) && ((there(u.cops[0]) && !down(u.cops[0])) || (there(u.cops[1]) && !down(u.cops[1])))) order.push_back(&u);
    std::sort(order.begin(), order.end(), [](const Unit* a, const Unit* b) { return apart(at(a->car), g_spot) > apart(at(b->car), g_spot); });
    const ULONGLONG now = GetTickCount64();
    const size_t leaving = order.size() > kStaying ? order.size() - kStaying : 0;
    for (size_t i = 0; i < order.size(); ++i) order[i]->leaveAt = now + (i < leaving ? 4000 + 1500 * i : 120000);
    clearRoute();
    farSirens(FALSE);
    ++g_done;
    dispatch("Copy, all terrorists down. Scene is secure. Good work.");
    hud::card("SCENE SECURE", {{"Terrorists stopped", std::to_string(g_shooters.size())}, {"Officers on scene", std::to_string(sent + 1)}, {"Officers lost", std::to_string(lost), lost > 0}});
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
    hud::card("CALLOUT: TERRORIST SHOOTING", {{"Place", g_place->name}, {"District", g_place->district}, {"Distance", away}, {"Response", "CODE 99 - ALL UNITS", true}});
    dispatch("All units, all units. Code 99, terrorist shooting at " + std::string(g_place->name) + ", " + g_place->district + ".", radio::Clip::Call);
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
            if (const Shooter* s = nearestShooter(me())) pointer::mark(s->ped, "TERRORIST");
            break;
        }
        default:
            tickLeaving(now);
            if (g_units.empty() || apart(at(me()), g_spot) > 250.f) release(), phase(Phase::None, "cleared");
            break;
    }
}

void work() {
    if (g_phase != Phase::Responding && g_phase != Phase::Scene) return;
    if (g_setUp == SetUp::Asked) {
        const int call = g_call;
        const bool ok = setUp();
        if (call == g_call) g_setUp = ok ? SetUp::Done : SetUp::Failed;
    } else if (g_streetKnown && g_first < kFirst && g_spots < 2 * kFirst && apart(at(me()), g_spot) < kPoliceAt) placeFirst();
    else if (GetTickCount64() > g_nextUnitAt && static_cast<int>(g_units.size()) < kUnits &&
             std::count_if(g_units.begin(), g_units.end(), [](const Unit& u) { return !u.arrived; }) < kTravelling)
        sendOnTheWay();
}

std::string takeReport() {
    const int n = g_done;
    g_done = 0;
    return n ? std::to_string(n) + (n == 1 ? " callout" : " callouts") : std::string();
}

}  // namespace callout
