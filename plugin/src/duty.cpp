#include "duty.h"

#include "hash64.h"
#include "host.h"
#include "natives.h"
#include "traffic.h"
#include "uniform.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <share.h>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <string>

namespace duty {
namespace {

// Station positions: "GTA VI Landmarks Data" (CC BY 4.0) by gtadb.org and contributors, https://map.gtadb.org.
// They are community-placed building positions, not yet checked in game; the ground under each is found on arrival.
// Force codes are read from the game's police ped names (s_m_x_<code>_policeambient_00 etc.); also unconfirmed.
const std::vector<Station> kStations = {
    {"Vice City Police Department", "VCPD", "Tequesta", "vc", -1252.6f, -1412.4f},
    {"Vice Beach Police Department", "VBPD", "Ocean Beach", "vb", 1494.9f, 400.2f},
    {"Vice Beach Police Department", "VBPD", "Washington Beach", "vb", 1383.1f, 2579.0f},
    {"Leonard County Sheriff's Office", "LCSO", "Belville", "lc", -1568.0f, 2538.1f},
    {"Leonard County Sheriff's Office", "LCSO", "Waning Sands", "lc", -26.3f, 4260.8f},
    {"Ambrosia Police Department", "APD", "Ambrosia", "ab", -2838.8f, 4266.2f},
    {"Belville Police Department", "BPD", "Belville", "bv", -1451.8f, 2860.5f},
    {"Capri Police Department", "CPD", "Capri", "ca", -7041.9f, 192.6f},
    {"Hamlet Police Department", "HPD", "Hamlet", "ha", -2645.9f, -3531.3f},
    {"Waning Sands Police Department", "WSPD", "Waning Sands", "ws", 144.2f, 4109.0f},
    {"Watson Bay Police Department", "WBPD", "Watson Bay", "wb", -4989.0f, -3375.9f},
};

// Police presets from Kerosene's vehicles.txt; which livery and light set belong to which force from the game data
// listed by the Save Garage project. The first car of a force is its default.
constexpr uint32_t kBuffalo = 0x845C4327, kStanier = 0x2CA274DE, kMontagne = 0xB6213FB3, kLowline = 0xA8CE1EF9,
                   kBison = 0x272B583F, kGauntlet = 0x087D0BC4, kLandstalker = 0x82D4A58C, kGranger = 0xF6263CCA,
                   kBlast = 0x825481B7;
const std::vector<PatrolCar> kCars = {
    {"vc", "Buffalo", "buffalo6", kBuffalo, 0x888559CA, 0x5603AC09},
    {"vc", "Stanier", "stanierg2", kStanier, 0x92B1CE13, 0x5603AC09},
    {"vc", "Montagne", "montagne", kMontagne, 0x87E79DD1, 0x5603AC09},
    {"vc", "Lowline", "lowline", kLowline, 0x7D06B144, 0x5603AC09},
    {"vb", "Buffalo", "buffalo6", kBuffalo, 0x05945925, 0x5603AC09},
    {"vb", "Bison", "bison1800", kBison, 0x719E7CF6, 0x5603AC09},
    {"vb", "Gauntlet", "gauntlet4", kGauntlet, 0x706CDACC, 0},
    {"vb", "Blast", "blast", kBlast, 0x414D456D, 0x5603AC09},
    {"lc", "Stanier", "stanierg2", kStanier, 0x0A172919, 0x17D1D9DD},
    {"lc", "Montagne", "montagne", kMontagne, 0x6314F401, 0x17D1D9DD},
    {"lc", "Bison", "bison1800", kBison, 0xC20D23F7, 0x17D1D9DD},
    {"lc", "Lowline", "lowline", kLowline, 0x7F8BC244, 0x17D1D9DD},
    {"lc", "Blast", "blast", kBlast, 0x1748E4B5, 0x17D1D9DD},
    {"ab", "Lowline", "lowline", kLowline, 0x162FF782, 0x82972784},
    {"ab", "Bison", "bison1800", kBison, 0x2CC247ED, 0x82972784},
    {"bv", "Buffalo", "buffalo6", kBuffalo, 0xE94E2194, 0x17D1D9DD},
    {"bv", "Landstalker", "landstalker2", kLandstalker, 0x16451492, 0x17D1D9DD},
    {"bv", "Gauntlet", "gauntlet4", kGauntlet, 0x5EBD43E5, 0},
    {"ca", "Buffalo", "buffalo6", kBuffalo, 0x7EBE88D0, 0x7E6C0562},
    {"ca", "Landstalker", "landstalker2", kLandstalker, 0xC42F5333, 0x7E6C0562},
    {"ca", "Gauntlet", "gauntlet4", kGauntlet, 0x35829E27, 0},
    {"ca", "Blast", "blast", kBlast, 0xD22E120B, 0x7E6C0562},
    {"ha", "Stanier", "stanierg2", kStanier, 0xDEC09781, 0x5603AC09},
    {"ha", "Granger", "granger", kGranger, 0xB9BB6F73, 0x5603AC09},
    {"ws", "Buffalo", "buffalo6", kBuffalo, 0xCF9815D3, 0x17D1D9DD},
    {"wb", "Blast", "blast", kBlast, 0xA2270D87, 0x7E6C0562},
};

constexpr int kDefaultMaxWanted = 5;

bool g_onDuty = false;
Vehicle g_car;
int g_carMarker = 0;
int g_maxWanted = 0;
int g_station = 0;
ULONGLONG g_lastGuard = 0;

Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vector3 v3(float x, float y, float z) { Vector3 v; v.x = x; v.y = y; v.z = z; return v; }

void place(Entity e, Vector3 p) { ENTITY::SET_ENTITY_COORDS(e, p, FALSE, FALSE, FALSE, FALSE, -1.0f); }

// The ground under AT. Adapted from ViceHook's ViceMenu (MIT): the native writes through plain pointers that must be
// 16-byte aligned, and leaves the height NaN when it faults (ViceHook catches the fault; three in a row and it stops
// calling the native for the session, so callers stop at two).
bool groundZ(Vector3 at, float* z, bool* faulted) {
    alignas(16) float normal[4] = {};
    alignas(16) float found = std::numeric_limits<float>::quiet_NaN();
    at.z = 1000.f;
    const bool ok = MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<Any>(&found), reinterpret_cast<Any>(normal)) != FALSE;
    *faulted = !ok && std::isnan(found);
    if (!ok) return false;
    *z = found;
    return true;
}

// Holds the player frozen where they are until the ground there has loaded (5 s at most), so they can't fall through.
void settle(Ped p) {
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    ULONGLONG loadedAt = 0;
    for (const ULONGLONG end = GetTickCount64() + 5000; GetTickCount64() < end; WAIT(0)) {
        STREAMING::REQUEST_COLLISION_AT_COORD(ENTITY::GET_ENTITY_COORDS(p, FALSE));
        const ULONGLONG now = GetTickCount64();
        loadedAt = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p) ? (loadedAt ? loadedAt : now) : 0;
        if (loadedAt && now - loadedAt >= 500) break;
    }
    ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
}

// The street by the building at AT: the nearest dry spot 25-55 m out that is about as low as the lowest one, so never
// its roof. Collision must have loaded. *FAULTED: the ground native faulted, ask again later.
bool streetSpot(Vector3 at, Vector3* spot, bool* faulted) {
    Vector3 found[24];
    int n = 0;
    float lowest = 1e6f;
    for (int i = 0; i < 24; ++i) {
        const float a = static_cast<float>(i % 8) * 0.7854f, r = 25.f + 15.f * static_cast<float>(i / 8);
        Vector3 p = v3(at.x + r * std::cos(a), at.y + r * std::sin(a), 0.f);
        const bool ok = groundZ(p, &p.z, faulted);
        if (*faulted) return false;
        if (ok && p.z > 0.5f) found[n++] = p, lowest = p.z < lowest ? p.z : lowest;  // under 0.5: the sea
    }
    for (int i = 0; i < n; ++i)
        if (found[i].z < lowest + 1.5f) return *spot = found[i], true;
    return false;
}

// Holds the player frozen above the station, behind a dark screen, until collision streams in and the street spot is
// known (the order ViceMenu found works under larp-based layers, where the ground native faults on unloaded
// collision). They stay frozen at the spot for bringCar. FALSE: put back.
bool goToStreet(float x, float y, Vector3* spot) {
    const Ped p = me();
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    const Vector3 from = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    const float hold = 150.f;  // collision loads around the player: held at 800 m it never did, at 150 m in ~3 s
    place(p, v3(x, y, hold));
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);

    const ULONGLONG start = GetTickCount64();
    ULONGLONG loadedAt = 0;
    int faults = 0;
    for (; GetTickCount64() - start < 20000 && faults < 2; WAIT(0)) {
        drawRect(0.f, 0.f, 1.f, 1.f, 0x0B0620FF);
        STREAMING::REQUEST_COLLISION_AT_COORD(v3(x, y, hold));
        const ULONGLONG now = GetTickCount64();
        loadedAt = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p) ? (loadedAt ? loadedAt : now) : 0;
        if (!loadedAt || now - loadedAt < 500) continue;
        bool faulted = false;
        if (streetSpot(v3(x, y, 0.f), spot, &faulted)) {
            place(p, v3(spot->x + 4.f, spot->y, spot->z + 1.f));  // beside where the car goes
            log("street at %.1f %.1f %.1f, %.0f m from the station, after %d ms", spot->x, spot->y, spot->z,
                std::hypot(spot->x - x, spot->y - y), static_cast<int>(now - start));
            return true;
        }
        if (faulted) log("ground probe faulted at %.0f %.0f", x, y), ++faults, loadedAt = 0;
    }
    place(p, from);
    ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    log("station at %.0f %.0f: no street found, put back", x, y);
    return false;
}

std::vector<uint32_t> partsOf(Vehicle v) {
    std::vector<uint32_t> list(512);
    const int n = getVehicleParts(v, list.data(), static_cast<int>(list.size()));
    list.resize(static_cast<size_t>(n < 0 ? 0 : n > 512 ? 512 : n));
    return list;
}

bool hasAny(const std::vector<uint32_t>& parts, std::initializer_list<uint32_t> wanted) {
    return std::find_first_of(parts.begin(), parts.end(), wanted.begin(), wanted.end()) != parts.end();
}

// What every police preset has and no plain car: the siren (found by Kerosene's authors).
const std::initializer_list<uint32_t> kSirenParts = {0x4FD248B1, 0xE98F6CA0, 0xECEABCD5, 0x8B99F1D5};
// The light bars: cmn_siren_roofbar1_02, 01 and 03 to 08. 02 sits on most of our models.
const std::initializer_list<uint32_t> kRoofBars = {0xB7EC0DD7, 0x5D95D924, 0xE858EEB0, 0x928E431C, 0x2D16F82B, 0x20DC5FB6, 0x0A893310, 0xFC37966D};
constexpr int kTries = 16;  // of fitPoliceCar, before a car is taken as it is

// No door lock, no "clone key" / hotwire prompt: the two natives clear the car's immobiliser. From Kerosene (MIT),
// whose authors checked it in game.
void unlock(Vehicle v) {
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
    VEHICLE::_0xE0EF4FFB6A7C23C7(v, FALSE);
    VEHICLE::_0xEF7185CF3B34C7C6(v, FALSE);
}

// Every police car near the player; the game may lock them again, so it is repeated.
void unlockPoliceCars() {
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    for (const Vehicle& v : traffic::vehicles()) {
        if (!ENTITY::DOES_ENTITY_EXIST(v)) continue;
        const Vector3 c = ENTITY::GET_ENTITY_COORDS(v, FALSE);
        if (std::hypot(c.x - at.x, c.y - at.y) < 30.f && (v == g_car || isLawVehicle(v))) unlock(v);
    }
}

}  // namespace

bool fitPoliceCar(Vehicle v, const PatrolCar& c, int attempt) {
    const std::vector<uint32_t> parts = partsOf(v);
    if (!hasAny(parts, kSirenParts) && attempt < kTries / 2) {  // the kit comes first: it takes off every part it doesn't list itself
        if (attempt % 4 == 0) vh::invoke<void>(0x6641A3E95C5A9BCFull, v, static_cast<uint64_t>(c.preset));  // Kerosene's authors found it
        return false;
    }
    bool all = true;
    for (const uint32_t part : {c.livery, c.lights})
        if (part && !hasAny(parts, {part})) all = false, addVehiclePart(v, part);
    if (!hasAny(parts, kRoofBars)) {
        // the model's own bar a few times, then the others in turn: for some models no list says which one fits
        const uint32_t own = !std::strcmp(c.model, "bison1800") ? 0xE858EEB0 : !std::strcmp(c.model, "gauntlet4") ? 0x5D95D924 : 0xB7EC0DD7;
        all = false, addVehiclePart(v, attempt < kTries / 2 ? own : kRoofBars.begin()[attempt % static_cast<int>(kRoofBars.size())]);
    }
    return all;
}

void logPoliceCar(Vehicle v, const PatrolCar& c) {
    const std::vector<uint32_t> parts = partsOf(v);
    uint32_t bar = 0;
    for (const uint32_t b : kRoofBars) bar = hasAny(parts, {b}) ? b : bar;
    log("car: %s %s: kit %s, livery %s, lights %s, roof bar %08X, %d parts", c.code, c.name, hasAny(parts, kSirenParts) ? "on" : "MISSING",
        hasAny(parts, {c.livery}) ? "on" : "MISSING", !c.lights || hasAny(parts, {c.lights}) ? "on" : "MISSING", bar, static_cast<int>(parts.size()));
}

bool finishPoliceCar(Vehicle v, const PatrolCar& c) {
    int good = 0;  // twice in a row: the kit swaps its parts in over some frames and may put its own back
    for (int i = 0; i < kTries && good < 2 && ENTITY::DOES_ENTITY_EXIST(v); ++i, WAIT(300)) good = fitPoliceCar(v, c, i) ? good + 1 : 0;
    logPoliceCar(v, c);
    return good == 2;
}

bool spawnPoliceCar(const PatrolCar& c, Vector3 spot, float heading, Vehicle* car, bool finish) {
    if (!host::spawnVehicle(vm::name64(c.model), v3(spot.x, spot.y, spot.z + 0.5f), heading, car)) {
        log("car: the game refused %s (see the lines above, or ViceHook.log)", c.model);
        *car = Vehicle{};
        return false;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(*car, TRUE, TRUE);  // the game must not clear it away mid-shift
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(*car, FALSE, 0, FALSE);
    if (!finish) fitPoliceCar(*car, c, 0);
    else if (!finishPoliceCar(*car, c)) showNotification("The car's police kit is not complete (see LeonidaFR.log)");
    unlock(*car);
    return true;
}

namespace {

// Brings the patrol car to SPOT, or to the road if the game knows one close by, and stands the player at its door.
// FALSE: no car; the player is on the street.
bool bringCar(const PatrolCar& c, Vector3 spot) {
    if (g_carMarker) mapMarkerRemove(g_carMarker), g_carMarker = 0;
    if (g_car.valid() && ENTITY::DOES_ENTITY_EXIST(g_car)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&g_car));
    g_car = Vehicle{};

    const Ped p = me();
    alignas(16) Vector3 node{};
    alignas(16) float heading[4] = {};
    // Asked once: waiting for a road gave nothing in 15 s at Tequesta.
    const bool road = PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(spot, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(heading), 1, 3.f, FALSE) &&
                      std::hypot(node.x - spot.x, node.y - spot.y) < 80.f;
    if (road) spot = node;
    if (!spawnPoliceCar(c, spot, road ? heading[0] : 0.f, &g_car)) {
        settle(p);
        return false;
    }
    place(p, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(g_car, v3(-2.f, 0.3f, 0.2f)));
    ENTITY::SET_ENTITY_HEADING(p, ENTITY::GET_ENTITY_HEADING(g_car));
    g_carMarker = mapMarkerAddForEntity(g_car, VH_MARKER_FRIENDLY);
    if (!g_carMarker) log("car: the game made no map marker");
    log("car: at %.1f %.1f %.1f on %s", spot.x, spot.y, spot.z, road ? "a road" : "open ground");
    settle(p);
    return true;
}

// Keeps the game's own police off the player. Ignoring them covers only the wanted system: officers still react to an
// armed player by themselves, so those nearby are also told to let such events pass, and let go of again further away.
std::vector<Ped> g_calmed;

void releaseCops(float beyond) {
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    for (size_t i = g_calmed.size(); i-- > 0;) {
        const Ped cop = g_calmed[i];
        if (ENTITY::DOES_ENTITY_EXIST(cop)) {
            const Vector3 c = ENTITY::GET_ENTITY_COORDS(cop, FALSE);
            if (std::hypot(c.x - at.x, c.y - at.y) <= beyond) continue;
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(cop, FALSE);
        }
        g_calmed.erase(g_calmed.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void policeOff() {
    const Ped p = me();
    const int stars = PLAYER::GET_PLAYER_WANTED_LEVEL(p);
    PLAYER::SET_MAX_WANTED_LEVEL(0);
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    PLAYER::SET_POLICE_IGNORE_PLAYER(p, TRUE);
    if (stars > 0) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        log("police: %d stars cleared", stars);
    }

    releaseCops(120.f);
    for (const Ped& cop : traffic::officers()) {
        if (cop == p || !ENTITY::DOES_ENTITY_EXIST(cop)) continue;
        bool known = false;
        for (const Ped& k : g_calmed) known = known || k == cop;
        if (!known) {
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(cop, TRUE);
            g_calmed.push_back(cop);
        }
        if (PED::IS_PED_IN_COMBAT(cop, p)) {  // already after the player
            TASK::CLEAR_PED_TASKS(cop, TRUE, FALSE);
            log("police: officer called off the player");
        }
    }
}

void policeOn() {
    releaseCops(-1.f);
    PLAYER::SET_MAX_WANTED_LEVEL(g_maxWanted > 0 ? g_maxWanted : kDefaultMaxWanted);
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(me(), FALSE);
    PLAYER::SET_POLICE_IGNORE_PLAYER(me(), FALSE);
}

}  // namespace

const std::vector<Station>& stations() { return kStations; }
std::vector<PatrolCar> patrolCars(int station) {
    std::vector<PatrolCar> cars;
    for (const PatrolCar& c : kCars)
        if (!std::strcmp(c.code, kStations[static_cast<size_t>(station)].code)) cars.push_back(c);
    return cars;
}
bool isLawVehicle(Vehicle v) { return vh::invoke<BOOL>(0x1A222320871FDED3ull, v) != FALSE; }
bool hasPart(Vehicle v, uint32_t part) {
    const std::vector<uint32_t> parts = partsOf(v);
    return std::find(parts.begin(), parts.end(), part) != parts.end();
}
bool onDuty() { return g_onDuty; }
int station() { return g_station; }
Vehicle patrolCar() { return g_car; }

// The folder the .asi is in. VISE runs it from there, or with enable_plugin_watch from a copy in .vise-hot below it.
// ViceHook runs a copy in %TEMP%, but ViceHook.dll itself is in the mods folder.
std::wstring modsFile(const wchar_t* name) {
    wchar_t buf[MAX_PATH] = {};
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&modsFile), &self);
    const std::wstring own(buf, GetModuleFileNameW(self, buf, MAX_PATH));
    if (GetModuleHandleW(L"vise_core.dll")) return own.substr(0, std::min(own.rfind(L"\\.vise-hot\\"), own.rfind(L'\\')) + 1) + name;
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const DWORD n = vh ? GetModuleFileNameW(vh, buf, MAX_PATH) : 0;
    const std::wstring p(buf, n);
    const size_t slash = p.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1)) + name;
}

void log(const char* fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    static FILE* f = _wfsopen(modsFile(L"LeonidaFR.log").c_str(), L"a", _SH_DENYNO);  // kept open: opening it took most of a line's time
    if (!f) return;
    fprintf(f, "[%02d:%02d:%02d] %s\n", t.wHour, t.wMinute, t.wSecond, msg);
    fflush(f);
}

void init() {
    if (PLAYER::GET_MAX_WANTED_LEVEL() == 0) policeOn();  // reloaded while on duty
}

void tick() {
    const ULONGLONG now = GetTickCount64();
    if (!g_onDuty || now - g_lastGuard < 500) return;  // the game's scripts set these back now and then
    g_lastGuard = now;
    policeOff();
    if (!PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE)) unlockPoliceCars();  // only matters when getting in
}

bool goOnDuty(int i, int car, int uniformKind) {
    if (i < 0 || i >= static_cast<int>(kStations.size())) return false;
    const std::vector<PatrolCar> cars = patrolCars(i);
    if (car < 0 || car >= static_cast<int>(cars.size())) return false;
    const Station& s = kStations[static_cast<size_t>(i)];
    log("going on duty: %s, %s", s.agency, s.place);
    showNotification("Leonida First Response: heading to the station...");
    // First of all, so the police have nothing to react to on arrival. On duty from here: goOffDuty undoes it all.
    if (!g_onDuty) g_maxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
    g_onDuty = true, g_station = i;
    policeOff();
    if (!uniform::wear(s.code, uniformKind)) showNotification("No uniform could be loaded (see LeonidaFR.log)");
    Vector3 spot{};
    if (!goToStreet(s.x, s.y, &spot)) {
        showNotification("Couldn't reach the station: ground didn't load. Try again.");
        goOffDuty();
        return false;
    }
    if (!bringCar(cars[static_cast<size_t>(car)], spot)) showNotification("No patrol car could be brought here (see LeonidaFR.log)");
    const std::string msg = std::string("On duty: ") + s.agency + ", " + s.place;
    showNotification(msg.c_str());
    return true;
}

void goOffDuty() {
    uniform::takeOff();
    if (g_onDuty) {
        policeOn();
        showNotification("Off duty");
    }
    if (g_carMarker) mapMarkerRemove(g_carMarker), g_carMarker = 0;
    if (g_car.valid()) {  // left where it is; the game may clear it away now
        if (ENTITY::DOES_ENTITY_EXIST(g_car)) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&g_car));
        g_car = Vehicle{};
    }
    g_onDuty = false;
    log("off duty");
}

void savePosition() {
    const Ped p = me();
    const Vector3 v = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    const float h = ENTITY::GET_ENTITY_HEADING(p);
    FILE* f = nullptr;
    if (_wfopen_s(&f, modsFile(L"LeonidaFR-positions.txt").c_str(), L"a") == 0 && f) {
        fprintf(f, "%.2f|%.2f|%.2f|%.1f\n", v.x, v.y, v.z, h);
        fclose(f);
    }
    char msg[96];
    snprintf(msg, sizeof(msg), "Saved %.1f %.1f %.1f (heading %.0f)", v.x, v.y, v.z, h);
    showNotification(msg);
}

}  // namespace duty
