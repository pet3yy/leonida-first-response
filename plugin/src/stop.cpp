#include "stop.h"

#include "duty.h"
#include "els.h"
#include "hash64.h"
#include "hud.h"
#include "natives.h"
#include "neonmenu.h"
#include "person.h"
#include "pointer.h"
#include "traffic.h"
#include "uniform.h"

#include <cmath>
#include <vector>

namespace stop {
namespace {

constexpr int kNormalDriving = 786603;  // GTA V's "drive normally" flags; unconfirmed for this game
constexpr float kLetGoAt = 150.f;       // further away than this the officer has given up on the stop

enum class Phase {
    None,
    PullingOver,  // told to stop
    Stopped,      // waiting for the officer; in the car or, when ordered, beside it
    ToMyCar,      // cuffed, walking to the patrol car
    Custody,      // in the patrol car, on the way to a station
    Leaving       // free to go, getting back in
};
enum class Do { None, Licence, Where, RunName, RunPlate, Out, Back, SearchThem, SearchCar, Warn, Ticket, Release, Cuff, Uncuff, MyCar, Transport };

Phase g_phase = Phase::None;
ULONGLONG g_since = 0;  // the phase's start
Vehicle g_target;       // the car that would be pulled over now
Ped g_driver;
Vehicle g_car;
int g_marker = 0;
Vector3 g_pullTo;
Person g_person;
Known g_known;
bool g_askedLicence = false, g_out = false, g_cuffed = false;
ULONGLONG g_lastHalt = 0, g_outAt = 0;
int g_seat = 2;

// Something that takes a moment: what is shown when it is done.
Do g_busy = Do::None;
ULONGLONG g_busyUntil = 0;

nm::Menu g_menu, g_talk, g_checks, g_search, g_end;  // the stop menu and its pages
Do g_do = Do::None;
volatile bool g_ePressed = false;
std::mt19937 g_rng;
int g_stops = 0, g_warnings = 0, g_tickets = 0, g_arrests = 0, g_wrongful = 0;

// A unit coming to collect an arrested person. Runs beside the next stop.
struct Transport {
    enum class Step { None, Coming, Loading, Going } step = Step::None;
    Vehicle car;
    Ped officer, suspect;
    ULONGLONG since = 0;
} g_unit;

Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vector3 v3(float x, float y, float z) { Vector3 v; v.x = x, v.y = y, v.z = z; return v; }
Vector3 at(Entity e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
bool there(Entity e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
float apart(Entity a, Entity b) { const Vector3 p = at(a), q = at(b); return std::hypot(p.x - q.x, p.y - q.y); }
bool seatedIn(Ped p, Vehicle v) { return PED::IS_PED_IN_VEHICLE(p, v, FALSE, FALSE, FALSE) != FALSE; }
bool onFoot() { return !PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE); }
void keep(Entity e) { ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE); }
void letGo(Entity& e) {
    if (there(e)) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&e));
    e = Entity{};
}
void remove(Entity& e) {
    if (there(e)) keep(e), ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    e = Entity{};
}
// The ped only does what it is told: no fleeing from the police car, no wandering off.
void obey(Ped p, bool on) {
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, on);
    PED::SET_PED_KEEP_TASK(p, on);
}
void halt(Vehicle v) { VEHICLE::BRING_VEHICLE_TO_HALT(v, 8.f, 5, FALSE, FALSE), g_lastHalt = GetTickCount64(); }
void drive(Ped driver, Vehicle v, Vector3 to, float speed) {
    TASK::TASK_VEHICLE_DRIVE_TO_COORD(driver, v, to, speed, 1, 0, kNormalDriving, 3.f, -1.f);
}

void phase(Phase p, const char* why) {
    static const char* const kNames[] = {"none", "pulling over", "stopped", "to my car", "custody", "leaving"};
    g_phase = p, g_since = GetTickCount64();
    duty::log("stop: %s (%s)", kNames[static_cast<int>(p)], why);
}

void dropMarker() {
    if (g_marker) mapMarkerRemove(g_marker);
    g_marker = 0;
}

// Ends the stop. The driver and car go back to the game's own traffic unless they have moved on elsewhere.
void finish(const char* why) {
    dropMarker();
    if (nm::isOpen(&g_menu)) nm::close();
    hud::clearCard();
    if (there(g_driver)) {
        if (g_cuffed) PED::SET_ENABLE_HANDCUFFS(g_driver, FALSE, FALSE);
        obey(g_driver, false);
        if (there(g_car) && seatedIn(g_driver, g_car)) {
            VEHICLE::SET_VEHICLE_ENGINE_ON(g_car, TRUE, TRUE, FALSE);
            TASK::TASK_VEHICLE_DRIVE_WANDER(g_driver, g_car, 14.f, kNormalDriving, FALSE);
        }
    }
    if (there(g_car)) VEHICLE::SET_VEHICLE_HANDBRAKE(g_car, FALSE), VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(g_car, FALSE, FALSE);
    letGo(g_driver), letGo(g_car);
    g_cuffed = g_out = g_askedLicence = false;
    g_busy = Do::None, g_outAt = 0;
    phase(Phase::None, why);
}

// The car straight ahead, going our way, with someone to stop in it. WHY: logs what was wrong with each car near.
Vehicle findTarget(bool why) {
    const Vehicle mine = PED::GET_VEHICLE_PED_IS_USING(me(), FALSE);
    // Forward from two points, as the spot beside the patrol car is found, which works in game.
    const Vector3 my = at(mine), nose = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(mine, v3(0.f, 1.f, 0.f));
    const float dx = nose.x - my.x, dy = nose.y - my.y;
    const std::vector<Vehicle>& cars = traffic::vehicles();
    Vehicle best;
    float bestAt = 1e6f;
    int logged = 0;
    if (why) duty::log("stop: looking ahead (%.2f %.2f) among %d cars", dx, dy, static_cast<int>(cars.size()));
    for (const Vehicle& v : cars) {
        if (v == mine || !there(v)) continue;
        const Vector3 p = at(v);
        const float ex = p.x - my.x, ey = p.y - my.y, ahead = ex * dx + ey * dy, side = std::fabs(ex * dy - ey * dx);
        if (ahead < 2.f || ahead > 45.f || side > 25.f || std::fabs(p.z - my.z) > 6.f) continue;
        const Vector3 front = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(v, v3(0.f, 1.f, 0.f));
        const float same = (front.x - p.x) * dx + (front.y - p.y) * dy;
        const Ped driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
        const char* wrong = side > 3.5f + 0.15f * ahead                 ? "too far to the side"  // wider with distance, for bends
                            : same < 0.4f                               ? "going another way"
                            : !there(driver) || driver == me()          ? "no driver"
                            : PED::IS_PED_DEAD_OR_DYING(driver, TRUE)   ? "driver dead"
                            : duty::isLawVehicle(v)                     ? "police car"
                                                                        : nullptr;
        if (why && logged < 12) ++logged, duty::log("stop:   %.0f m ahead, %.1f m aside, direction %.2f: %s", ahead, side, same, wrong ? wrong : "can be stopped");
        if (!wrong && ahead + 2.f * side < bestAt) best = v, bestAt = ahead + 2.f * side;
    }
    return best;
}

void begin(Vehicle v) {
    g_car = v, g_driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
    if (!there(g_driver)) return;
    keep(g_car), keep(g_driver), obey(g_driver, true);
    g_person = makePerson(PED::IS_PED_MALE(g_driver) != FALSE, g_rng);
    g_known = {};
    g_marker = mapMarkerAddForEntity(g_car, VH_MARKER_OBJECTIVE);
    // To the right and ahead. shortcut: along the car's own direction, so a bend skews it; road data would fix that.
    const float speed = ENTITY::GET_ENTITY_SPEED(g_car), ahead = speed < 1.f ? 10.f : speed * 2.f < 12.f ? 12.f : speed * 2.f > 34.f ? 34.f : speed * 2.f;
    g_pullTo = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(g_car, v3(3.2f, ahead, 0.f));
    drive(g_driver, g_car, g_pullTo, 8.f);
    VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(g_car, FALSE, TRUE);
    ++g_stops;
    duty::log("stop: signalled at %.1f m/s, target %.0f m ahead; driver %s, trouble %d", speed, ahead, g_person.name.c_str(), g_person.trouble());
    phase(Phase::PullingOver, "signalled");
}

void busy(Do what, ULONGLONG ms) { g_busy = what, g_busyUntil = GetTickCount64() + ms; }

std::string grounds() {
    std::string all;
    for (const std::string& g : ::grounds(g_person, g_known)) all += (all.empty() ? "" : ", ") + g;
    return all;
}

// Off in custody or with a transport unit: was it right?
void booked() {
    const std::string why = grounds();
    ++g_arrests;
    if (why.empty()) ++g_wrongful;
    showNotification((why.empty() ? g_person.name + " was released: no grounds for the arrest" : "Arrest of " + g_person.name + " stands: " + why).c_str());
    duty::log("stop: arrest %s", why.empty() ? "without grounds" : why.c_str());
}

// The suspect is someone else's job now: the stop is over, they are kept.
Ped handOver() {
    const Ped p = g_driver;
    g_driver = Ped{};
    return p;
}

bool callUnit() {
    if (g_unit.step != Transport::Step::None) return showNotification("A unit is already on its way"), false;
    const Vector3 from = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(g_car, v3(0.f, -90.f, 0.f));
    alignas(16) Vector3 node{};
    alignas(16) float heading[4] = {};
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(from, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(heading), 1, 3.f, FALSE) ||
        std::hypot(node.x - from.x, node.y - from.y) > 80.f)
        return duty::log("unit: no road near"), false;
    const std::string force = duty::stations()[static_cast<size_t>(duty::station())].code;
    if (!duty::spawnPoliceCar(duty::patrolCars(duty::station())[0], node, heading[0], &g_unit.car)) return false;
    if (!spawnPed(vm::name64("s_m_x_" + force + "_" + uniform::kinds(force)[0].suffix + "_00"), v3(node.x, node.y, node.z + 2.f), 0.f, &g_unit.officer)) {
        remove(g_unit.officer), remove(g_unit.car);
        return duty::log("unit: no officer"), false;
    }
    keep(g_unit.officer), obey(g_unit.officer, true);
    PED::SET_PED_INTO_VEHICLE(g_unit.officer, g_unit.car, -1);
    VEHICLE::SET_VEHICLE_ENGINE_ON(g_unit.car, TRUE, TRUE, FALSE);
    drive(g_unit.officer, g_unit.car, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(g_car, v3(2.f, -16.f, 0.f)), 14.f);
    g_unit.step = Transport::Step::Coming, g_unit.since = GetTickCount64();
    duty::log("unit: coming from %.0f m", std::hypot(node.x - at(g_car).x, node.y - at(g_car).y));
    return true;
}

void unitGone() {
    remove(g_unit.suspect);
    letGo(g_unit.officer), letGo(g_unit.car);
    g_unit.step = Transport::Step::None;
}

void tickUnit() {
    Transport& u = g_unit;
    if (u.step == Transport::Step::None) return;
    const ULONGLONG passed = GetTickCount64() - u.since;
    const auto next = [&u](Transport::Step s, const char* what) { u.step = s, u.since = GetTickCount64(), duty::log("unit: %s", what); };
    if (!there(u.suspect) || !there(u.car) || !there(u.officer)) return duty::log("unit: lost"), unitGone();
    switch (u.step) {
        case Transport::Step::Coming:
            if (apart(u.car, u.suspect) < 14.f) {
                halt(u.car);
                TASK::TASK_ENTER_VEHICLE(u.suspect, u.car, 20000, 2, 1.f, 1);
                next(Transport::Step::Loading, "arrived");
            } else if (passed > 45000) {  // stuck in traffic: no point in making the officer wait for it
                duty::log("unit: stuck %.0f m away", apart(u.car, u.suspect));
                showNotification("The unit took your suspect away");
                unitGone();
            }
            break;
        case Transport::Step::Loading:
            if (!seatedIn(u.suspect, u.car)) {
                if (passed > 15000) PED::SET_PED_INTO_VEHICLE(u.suspect, u.car, passed > 17000 ? 1 : 2);
                if (passed > 20000) unitGone();
            } else if (passed > 3000) {
                TASK::TASK_VEHICLE_DRIVE_WANDER(u.officer, u.car, 14.f, kNormalDriving, FALSE);
                next(Transport::Step::Going, "loaded");
            }
            break;
        default:
            if (apart(u.car, me()) > 120.f || passed > 40000) duty::log("unit: gone"), unitGone();
            break;
    }
}

// ---- what the officer does ----

void driverSays(const std::string& line) { hud::say(g_known.name || g_askedLicence ? g_person.name : "DRIVER", line); }

void act(Do what) {
    duty::log("stop: action %d", static_cast<int>(what));
    switch (what) {
        case Do::Licence:
            g_askedLicence = true;
            if (g_person.licence == "None") driverSays("I, uh, don't have one on me. I can give you my name.");
            else driverSays("Sure. Here you go.");
            hud::card(g_person.licence == "None" ? "NO LICENCE SHOWN" : "DRIVER'S LICENCE", {{"Name", g_person.name}, {"Born", g_person.born}, {"State", "Leonida"}});
            break;
        case Do::Where: driverSays(whereTo(g_person, g_rng)); break;
        case Do::RunName: hud::say("YOU", "Dispatch, run a name for me: " + g_person.name + "."), busy(what, 3000); break;
        case Do::RunPlate: hud::say("YOU", "Dispatch, I need a check on a plate."), busy(what, 3000); break;
        case Do::Out:
            hud::say("YOU", "Step out of the car for me, please.");
            TASK::TASK_LEAVE_VEHICLE(g_driver, g_car, 0, Entity{}, 0, 0);
            g_out = true, g_outAt = GetTickCount64();
            break;
        case Do::Back:
            hud::say("YOU", "You can get back in your car.");
            TASK::TASK_ENTER_VEHICLE(g_driver, g_car, 15000, -1, 1.f, 1);
            g_out = false, g_outAt = GetTickCount64();
            break;
        case Do::SearchThem:
            hud::say("YOU", "Hands up where I can see them.");
            TASK::TASK_HANDS_UP(g_driver, 4500, me(), -1, 0);
            busy(what, 4000);
            break;
        case Do::SearchCar:
            hud::say("YOU", "Stay there. I'm going to look through the car.");
            for (const int door : {0, 1}) VEHICLE::SET_VEHICLE_DOOR_OPEN(g_car, door, FALSE, FALSE);
            busy(what, 5000);
            break;
        case Do::Warn:
        case Do::Ticket:
        case Do::Release: {
            g_warnings += what == Do::Warn, g_tickets += what == Do::Ticket;
            hud::say("YOU", what == Do::Warn ? "I'm letting you off with a warning. Drive safely." : what == Do::Ticket ? "Here's your ticket. Drive safely."
                                                                                                                   : "You're free to go. Have a good one.");
            const std::string known = grounds();
            if (!known.empty()) showNotification(("You let " + g_person.name + " go despite: " + known).c_str());
            if (!seatedIn(g_driver, g_car)) TASK::TASK_ENTER_VEHICLE(g_driver, g_car, 15000, -1, 1.f, 1);
            nm::close(), hud::clearCard(), dropMarker();
            phase(Phase::Leaving, "free to go");
            break;
        }
        case Do::Cuff:
            hud::say("YOU", "Turn around. You're under arrest.");
            TASK::CLEAR_PED_TASKS(g_driver, TRUE, FALSE);
            PED::SET_ENABLE_HANDCUFFS(g_driver, TRUE, FALSE);
            TASK::TASK_STAND_STILL(g_driver, -1);
            g_cuffed = true;
            break;
        case Do::Uncuff:
            PED::SET_ENABLE_HANDCUFFS(g_driver, FALSE, FALSE);
            g_cuffed = false;
            break;
        case Do::MyCar: {
            const Vehicle mine = duty::patrolCar();
            if (!there(mine) || apart(mine, g_driver) > 40.f) return showNotification("Your patrol car is too far away");
            g_seat = 2;
            TASK::TASK_ENTER_VEHICLE(g_driver, mine, 20000, g_seat, 1.f, 1);
            nm::close(), hud::clearCard();
            phase(Phase::ToMyCar, "walking to the patrol car");
            break;
        }
        case Do::Transport:
            if (!callUnit()) {
                if (g_unit.step == Transport::Step::None) showNotification("No unit can get here. Use your own car.");
                return;
            }
            hud::say("DISPATCH", "Copy, a unit is on its way to collect them.");
            booked();
            g_unit.suspect = handOver();
            g_cuffed = false;  // stays cuffed, but is the unit's now
            finish("handed to a unit");
            break;
        default: break;
    }
}

void result(Do what) {
    switch (what) {
        case Do::RunName: {
            g_known.name = true;
            hud::card("DISPATCH: NAME CHECK", {{"Name", g_person.name}, {"Born", g_person.born},
                                               {"Licence", g_person.licence == "None" ? "Never issued" : g_person.licence, g_person.licence != "Valid"},
                                               {"Warrants", g_person.warrant.empty() ? "None" : g_person.warrant, !g_person.warrant.empty()}});
            hud::say("DISPATCH", g_person.warrant.empty() ? "No wants or warrants on that name." : "Be advised, there's an open warrant on that name.");
            break;
        }
        case Do::RunPlate:
            g_known.plate = true;
            hud::card("DISPATCH: PLATE CHECK", {{"Registered to", g_person.owner}, {"Insurance", g_person.insured ? "Valid" : "NONE", !g_person.insured},
                                                {"Stolen", g_person.stolen ? "REPORTED STOLEN" : "No", g_person.stolen}});
            hud::say("DISPATCH", g_person.stolen ? "That vehicle comes back stolen." : g_person.insured ? "That plate comes back clean." : "No insurance on file for that one.");
            break;
        case Do::SearchThem:
            g_known.searchedThem = true;
            hud::say("YOU", g_person.onThem.empty() ? "Nothing on them." : "Found " + g_person.onThem + ".");
            TASK::TASK_STAND_STILL(g_driver, -1);
            break;
        case Do::SearchCar:
            g_known.searchedCar = true;
            for (const int door : {0, 1}) VEHICLE::SET_VEHICLE_DOOR_SHUT(g_car, door, FALSE);
            hud::say("YOU", g_person.inCar.empty() ? "The car's clean." : "Found " + g_person.inCar + ".");
            break;
        default: break;
    }
}

// At most six rows, whatever the state; what has been done already is left out. Callbacks only note the choice: it runs
// from tick(), outside the menu's own handling.
void buildMenu() {
    for (nm::Menu* m : {&g_menu, &g_talk, &g_checks, &g_search, &g_end}) m->items.clear(), m->cur = m->top = 0, m->compact = true;
    const auto add = [](nm::Menu& m, const char* label, const char* desc, Do what) {
        m.items.push_back(nm::button(label, desc, [what](nm::Item&) { g_do = what; }));
    };
    const auto page = [](const char* label, const char* desc, nm::Menu& m, const char* title) {
        m.subtitle = title;
        if (!m.items.empty()) g_menu.items.push_back(nm::submenu(label, desc, &m));
    };
    g_menu.subtitle = g_askedLicence ? g_person.name : "TRAFFIC STOP";
    for (char& c : g_menu.subtitle) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

    if (!g_askedLicence) add(g_talk, "Ask for Licence", "Name and date of birth.", Do::Licence);
    add(g_talk, "Ask Where They're Going", "People with something to hide don't always have a good answer.", Do::Where);
    if (g_askedLicence && !g_known.name) add(g_checks, "Run the Name", "Licence and open warrants.", Do::RunName);
    if (!g_known.plate) add(g_checks, "Run the Plate", "Owner, insurance, and whether it's stolen.", Do::RunPlate);
    if (!g_known.searchedThem) add(g_search, "Search Them", "Pockets and waistband.", Do::SearchThem);
    if (!g_known.searchedCar) add(g_search, "Search the Car", "Doors open, under the seats, the lot.", Do::SearchCar);
    add(g_end, "Give a Warning", "They drive off with a warning.", Do::Warn);
    add(g_end, "Write a Ticket", "They drive off with a ticket.", Do::Ticket);
    add(g_end, "Let Them Go", "They drive off.", Do::Release);

    if (g_cuffed) {
        add(g_menu, "Put in My Car", "In the back. Drive them to a station.", Do::MyCar);
        add(g_menu, "Call a Transport Unit", "A car from your agency collects them.", Do::Transport);
        page("Search", "The person or the car.", g_search, "SEARCH");
        add(g_menu, "Take the Cuffs Off", "Changed your mind.", Do::Uncuff);
        return;
    }
    page("Talk", "Ask them something.", g_talk, "TALK");
    page("Check With Dispatch", "Run the name or the plate.", g_checks, "DISPATCH");
    if (!g_out) add(g_menu, "Order Out of the Car", "Needed before a search or an arrest.", Do::Out);
    else {
        page("Search", "The person or the car.", g_search, "SEARCH");
        add(g_menu, "Arrest", "Have a reason: a warrant, a stolen car, no licence, or something you found.", Do::Cuff);
        add(g_menu, "Back in the Car", "They get back in and wait.", Do::Back);
    }
    page("End the Stop", "Warning, ticket or let them go.", g_end, "END THE STOP");
}

void tickStopped(ULONGLONG now) {
    // Still and patient. Not "undriveable": the game makes drivers leave such a car.
    if (seatedIn(g_driver, g_car)) {
        if (now - g_lastHalt > 4000) halt(g_car);
        if (g_out && now - g_outAt > 7000) duty::log("stop: didn't get out, moved out"), TASK::TASK_LEAVE_VEHICLE(g_driver, g_car, 16, Entity{}, 0, 0), g_outAt = now;
    } else if (g_out && g_outAt && now - g_outAt > 1500) {
        g_outAt = 0;
        TASK::TASK_TURN_PED_TO_FACE_ENTITY(g_driver, me(), 3000, 0.f, 0.f, 0.f);
    } else if (!g_out && now - g_outAt > 15000) PED::SET_PED_INTO_VEHICLE(g_driver, g_car, -1), g_outAt = now;

    if (g_busy != Do::None && now >= g_busyUntil) {
        const Do done = g_busy;
        g_busy = Do::None;
        result(done);
        if (nm::isOpen(&g_menu)) buildMenu(), nm::open(&g_menu);  // what it found out changes the choices
    }

    const bool atDriver = onFoot() && (apart(me(), g_driver) < (g_out ? 3.5f : 2.6f));
    if (nm::isOpen(&g_menu)) {
        if (!onFoot() || apart(me(), g_driver) > 12.f) return nm::close();
        if (g_do == Do::None || g_busy != Do::None) return;  // one thing at a time: the choice waits its turn
        const Do what = g_do;
        g_do = Do::None;
        act(what);
        if (g_phase == Phase::Stopped && nm::isOpen(&g_menu)) buildMenu(), nm::open(&g_menu);  // back to its first page
        return;
    }
    if (nm::isOpen()) return;
    if (!atDriver) return pointer::mark(g_out ? Entity(g_driver) : Entity(g_car), "TRAFFIC STOP");
    hud::prompt("E", g_out ? "TALK" : "TALK TO THE DRIVER");
    blockGameKey('E');
    if (g_ePressed) {
        if (!g_askedLicence && !g_out && g_busy == Do::None && !g_known.plate) driverSays(greeting(g_person, g_rng));
        g_do = Do::None;
        buildMenu();
        nm::open(&g_menu);
    }
}

void tickCustody(ULONGLONG now) {
    const Vehicle mine = duty::patrolCar();
    if (!there(mine)) return finish("the patrol car is gone");
    if (!seatedIn(g_driver, mine)) {
        if (now - g_since > 3000) PED::SET_PED_INTO_VEHICLE(g_driver, mine, g_seat), g_since = now;
        return;
    }
    const Vector3 p = at(mine);
    for (const duty::Station& s : duty::stations())
        if (std::hypot(s.x - p.x, s.y - p.y) < 60.f && ENTITY::GET_ENTITY_SPEED(mine) < 1.f) {
            booked();
            Ped suspect = handOver();
            remove(suspect);
            g_cuffed = false;
            return finish("booked");
        }
}

void startCustody() {
    // The suspect's car stays behind, the game may clear it away; the marker shows the nearest station.
    dropMarker();
    if (there(g_car)) VEHICLE::SET_VEHICLE_HANDBRAKE(g_car, FALSE);
    letGo(g_car);
    const Vector3 p = at(g_driver);
    const duty::Station* to = &duty::stations()[0];
    for (const duty::Station& s : duty::stations())
        if (std::hypot(s.x - p.x, s.y - p.y) < std::hypot(to->x - p.x, to->y - p.y)) to = &s;
    g_marker = mapMarkerAdd(v3(to->x, to->y, 5.f), VH_MARKER_OBJECTIVE);
    showNotification((std::string("Drive to the station: ") + to->short_ + ", " + to->place + ". Stop outside to book them.").c_str());
    phase(Phase::Custody, "in the patrol car");
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (key == 'E' && !isUp && !wasDown) g_ePressed = true;
}

void tickPhase() {
    const ULONGLONG now = GetTickCount64(), passed = now - g_since;
    if (g_phase == Phase::None) {
        static ULONGLONG looked = 0;
        if (!els::driving() || nm::isOpen()) return g_target = Vehicle{}, void();
        blockGameKey('E');
        if (els::stage() == 0) {
            g_target = Vehicle{};
            if (g_ePressed) showNotification("Lights on first: tap Q");
            return;
        }
        if (g_ePressed || now - looked > 250) looked = now, g_target = findTarget(g_ePressed);
        if (!there(g_target)) {
            static ULONGLONG told = 0;
            if (g_ePressed && now - told > 4000) told = now, showNotification("No car ahead to pull over. Get behind one.");
            return;
        }
        pointer::mark(g_target, "CAR AHEAD");
        hud::prompt("E", "PULL OVER");
        if (g_ePressed) begin(g_target);
        return;
    }
    if (!there(g_driver) || PED::IS_PED_DEAD_OR_DYING(g_driver, TRUE)) return finish("the driver is dead or gone");
    if (g_phase != Phase::Custody && g_phase != Phase::ToMyCar && (!there(g_car) || apart(me(), g_car) > kLetGoAt)) return finish("left behind");

    switch (g_phase) {
        case Phase::PullingOver: {
            const float speed = ENTITY::GET_ENTITY_SPEED(g_car);
            const Vector3 p = at(g_car);
            pointer::mark(g_car, "PULLING OVER");
            const bool arrived = std::hypot(p.x - g_pullTo.x, p.y - g_pullTo.y) < 5.f;
            if (arrived || passed > 10000 || (passed > 3000 && speed < 0.5f)) {
                halt(g_car);
                TASK::TASK_VEHICLE_TEMP_ACTION(g_driver, g_car, 1, 3000);  // brake; ends the driving task
                VEHICLE::SET_VEHICLE_HANDBRAKE(g_car, TRUE);
                VEHICLE::SET_VEHICLE_ENGINE_ON(g_car, FALSE, TRUE, TRUE);
                duty::log("stop: halted after %d ms, %.1f m from the spot, %.1f m/s", static_cast<int>(passed), std::hypot(p.x - g_pullTo.x, p.y - g_pullTo.y), speed);
                g_outAt = now;
                phase(Phase::Stopped, arrived ? "at the side" : "where they were");
                showNotification("Walk up to the driver");
            }
            break;
        }
        case Phase::Stopped: tickStopped(now); break;
        case Phase::ToMyCar: {
            const Vehicle mine = duty::patrolCar();
            if (!there(mine)) return finish("the patrol car is gone");
            if (seatedIn(g_driver, mine)) return startCustody();
            if (passed > 15000) {  // couldn't walk there: placed, the next seat a moment later if that one won't take them
                static const int kSeats[3] = {2, 1, 0};
                const ULONGLONG tries = (passed - 15000) / 1000;
                if (tries >= 3) return showNotification("They won't fit in your car. Call a unit instead."), TASK::TASK_STAND_STILL(g_driver, -1), phase(Phase::Stopped, "no seat");
                g_seat = kSeats[tries];
                PED::SET_PED_INTO_VEHICLE(g_driver, mine, g_seat);
            }
            break;
        }
        case Phase::Custody: tickCustody(now); break;
        case Phase::Leaving:
            if (seatedIn(g_driver, g_car) ? passed > 2500 : passed > 18000) finish("drove off");
            break;
        default: break;
    }
}

}  // namespace

void init() {
    g_rng.seed(static_cast<unsigned>(GetTickCount64()));
    keyboardHandlerRegister(onKey);
}
void shutdown() { keyboardHandlerUnregister(onKey); }

void tick() {
    if (duty::onDuty()) tickPhase();
    tickUnit();
    g_ePressed = false;
}

void cancel() {
    if (g_phase != Phase::None) finish("off duty");
    if (g_unit.step != Transport::Step::None) unitGone();
}

std::string takeReport() {
    std::string s;
    const auto add = [&s](int n, const char* one, const char* many) {
        if (n) s += (s.empty() ? "" : ", ") + std::to_string(n) + " " + (n == 1 ? one : many);
    };
    add(g_stops, "stop", "stops"), add(g_warnings, "warning", "warnings"), add(g_tickets, "ticket", "tickets");
    add(g_arrests, "arrest", "arrests"), add(g_wrongful, "wrongful arrest", "wrongful arrests");
    g_stops = g_warnings = g_tickets = g_arrests = g_wrongful = 0;
    return s;
}

}  // namespace stop
