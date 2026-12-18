#include "duty.h"

#include "hash64.h"
#include "natives.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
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

// Models and police presets: Kerosene's vehicles.txt, read there from the game files. Which agency each livery
// belongs to isn't known yet, so they are numbered.
const std::vector<PatrolCar> kCars = {
    {"Stanier 1", "stanierg2", 0x8BDE041C},   {"Stanier 2", "stanierg2", 0x2CA274DE},
    {"Stanier 3", "stanierg2", 0x7F8AE636},   {"Stanier 4", "stanierg2", 0xD75192A7},
    {"Buffalo 1", "buffalo6", 0x845C4327},    {"Buffalo 2", "buffalo6", 0x84F29776},
    {"Buffalo 3", "buffalo6", 0x6FCFC207},    {"Buffalo Classic", "buffalo", 0x1FD2CC6C},
    {"Gauntlet 1", "gauntlet4", 0x087D0BC4},  {"Gauntlet 2", "gauntlet4", 0x829DF565},
    {"Granger", "granger", 0xF6263CCA},       {"Landstalker", "landstalker2", 0x82D4A58C},
    {"Bison 1", "bison1800", 0x272B583F},     {"Bison 2", "bison1800", 0x916E4C03},
};

constexpr int kDefaultMaxWanted = 5;

bool g_onDuty = false;
Vehicle g_car;
int g_carMarker = 0;
int g_maxWanted = 0;
ULONGLONG g_lastGuard = 0;
uint32_t g_ownOutfit = 0, g_uniform = 0;

Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vector3 v3(float x, float y, float z) { Vector3 v; v.x = x; v.y = y; v.z = z; return v; }

// A file next to ViceHook.dll: the mods folder. (Our own .asi runs from a copy in %TEMP%, so not next to it.)
std::wstring modsFile(const wchar_t* name) {
    wchar_t buf[MAX_PATH] = {};
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    const DWORD n = vh ? GetModuleFileNameW(vh, buf, MAX_PATH) : 0;
    std::wstring p(buf, n);
    const size_t slash = p.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring() : p.substr(0, slash + 1)) + name;
}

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

// Holds the player frozen above the spot until collision streams in, then sets them on the ground (the order ViceMenu
// found works under larp-based layers, where the ground native faults on unloaded collision). FALSE: put back.
bool teleportTo(float x, float y) {
    const Ped p = me();
    if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    const Vector3 from = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    const float hold = 150.f;  // collision loads around the player: held at 800 m it never did, at 150 m in ~3 s
    place(p, v3(x, y, hold));
    ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);

    ULONGLONG loadedAt = 0;
    int faults = 0;
    float z = 0.f;
    bool found = false;
    for (const ULONGLONG end = GetTickCount64() + 20000; GetTickCount64() < end; WAIT(0)) {
        STREAMING::REQUEST_COLLISION_AT_COORD(v3(x, y, hold));
        const ULONGLONG now = GetTickCount64();
        loadedAt = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p) ? (loadedAt ? loadedAt : now) : 0;
        if (!loadedAt || now - loadedAt < 500 || faults >= 2) continue;
        bool faulted = false;
        if (groundZ(v3(x, y, 0.f), &z, &faulted)) { found = true; break; }
        if (faulted) log("ground probe faulted at %.0f %.0f", x, y), ++faults;
    }
    if (!found) {
        place(p, from);
        ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
        log("teleport to %.0f %.0f: no ground found, put back", x, y);
        return false;
    }
    place(p, v3(x, y, z + 1.0f));
    settle(p);  // collision that loaded from 150 m up can stop short of the ground
    log("teleported to %.1f %.1f %.1f", x, y, z + 1.0f);
    return true;
}

// The uniform is copied off a hidden police ped of that force (outfitSave), then put on the player (outfitApply).
bool wearUniform(const Station& s) {
    const Ped p = me();
    const char g = PED::IS_PED_MALE(p) ? 'm' : 'f';
    std::vector<std::string> names;
    char buf[64];
    for (const char* kind : {"policeambient", "policebeach", "policebike", "policedispatch", "policeboat"}) {
        snprintf(buf, sizeof(buf), "s_%c_x_%s_%s_00", g, s.code, kind);
        names.push_back(buf);
    }
    snprintf(buf, sizeof(buf), "s_%c_x_vb_policeambient_00", g);  // fallback: a force known to have a patrol uniform
    names.push_back(buf);

    const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, v3(0.f, -3.f, 0.f));
    for (const std::string& n : names) {
        Ped cop;
        if (!spawnPed(vm::name64(n), at, 0.f, &cop)) {  // unknown models are refused; ViceHook.log says why
            if (cop.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&cop));
            continue;
        }
        ENTITY::SET_ENTITY_VISIBLE(cop, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(cop, TRUE);
        const uint32_t o = outfitSave(cop);
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&cop));
        if (!o) { log("uniform %s: no outfit saved", n.c_str()); continue; }
        if (!g_ownOutfit) g_ownOutfit = outfitSave(p);
        if (outfitApply(p, o)) {
            if (g_uniform) outfitRelease(g_uniform);
            g_uniform = o;
            log("uniform %s applied", n.c_str());
            return true;
        }
        log("uniform %s: outfitApply failed", n.c_str());
        outfitRelease(o);
    }
    return false;
}

// The nearest road within 150 m. Roads load a while after a teleport, and until then the game finds none: keep asking.
bool findRoad(Vector3 at, Vector3* pos, float* heading) {
    const ULONGLONG start = GetTickCount64();
    float away = -1.f;
    for (; GetTickCount64() - start < 15000; WAIT(100)) {
        alignas(16) Vector3 node{};
        alignas(16) float h[4] = {};
        if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(h), 1, 3.f, FALSE)) continue;
        away = std::hypot(node.x - at.x, node.y - at.y);
        if (away > 150.f) continue;  // a far one can be all that has loaded so far
        *pos = node;
        *heading = h[0];
        log("car: road %.0f m away, found after %d ms", away, static_cast<int>(GetTickCount64() - start));
        return true;
    }
    log("car: no road within 150 m after 15 s (nearest seen: %.0f m, -1 = none)", away);
    return false;
}

// Without a road: the lowest dry ground around the building, so nobody is left on its roof.
bool findGround(Vector3 at, Vector3* pos) {
    float best = at.z - 2.f;
    bool found = false;
    int faults = 0;
    for (int i = 0; i < 24 && faults < 2; ++i) {
        const float a = static_cast<float>(i % 8) * 0.7854f, r = 25.f + 15.f * static_cast<float>(i / 8);
        const Vector3 spot = v3(at.x + r * std::cos(a), at.y + r * std::sin(a), 0.f);
        float z = 0.f;
        bool faulted = false;
        if (groundZ(spot, &z, &faulted) && z > 0.5f && z < best) best = z, *pos = v3(spot.x, spot.y, z), found = true;
        faults += faulted;
    }
    log(found ? "car: using open ground at %.1f %.1f %.1f" : "car: no lower ground around the station", pos->x, pos->y, pos->z);
    return found;
}

// Parks the patrol car on the nearest road and stands the player at the driver's door. FALSE: no car.
bool bringCar(const PatrolCar& c) {
    if (g_carMarker) mapMarkerRemove(g_carMarker), g_carMarker = 0;
    if (g_car.valid() && ENTITY::DOES_ENTITY_EXIST(g_car)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&g_car));
    g_car = Vehicle{};

    const Ped p = me();
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    Vector3 node{};
    float heading = 0.f;
    if (!findRoad(at, &node, &heading) && !findGround(at, &node)) return false;
    if (!spawnVehicle(vm::name64(c.model), v3(node.x, node.y, node.z + 0.5f), heading, &g_car)) {
        log("car: the game refused %s (ViceHook.log says why)", c.model);
        g_car = Vehicle{};
        place(p, v3(node.x, node.y, node.z + 1.f));  // no car, but down on the street
        settle(p);
        return false;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(g_car, TRUE, TRUE);  // the game must not clear it away mid-shift
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(g_car, FALSE, 0, FALSE);
    const bool dressed = addVehiclePart(g_car, c.preset) != FALSE;
    log("car: %s at %.1f %.1f %.1f, police preset %s", c.name, node.x, node.y, node.z,
        dressed ? "on" : "REFUSED");

    const Vector3 door = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(g_car, v3(-2.f, 0.3f, 0.2f));
    place(p, door);
    settle(p);
    ENTITY::SET_ENTITY_HEADING(p, ENTITY::GET_ENTITY_HEADING(g_car));
    g_carMarker = mapMarkerAddForEntity(g_car, VH_MARKER_FRIENDLY);
    if (!g_carMarker) log("car: the game made no map marker");
    return true;
}

// The game's own police would attack an officer who draws a gun: no wanted level, and they ignore the player.
void policeOff() {
    PLAYER::SET_MAX_WANTED_LEVEL(0);
    PLAYER::SET_POLICE_IGNORE_PLAYER(me(), TRUE);
}

}  // namespace

const std::vector<Station>& stations() { return kStations; }
const std::vector<PatrolCar>& patrolCars() { return kCars; }
bool onDuty() { return g_onDuty; }
Vehicle patrolCar() { return g_car; }

void log(const char* fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    FILE* f = nullptr;
    if (_wfopen_s(&f, modsFile(L"LeonidaFR.log").c_str(), L"a") == 0 && f) {
        fprintf(f, "[%02d:%02d:%02d] %s\n", t.wHour, t.wMinute, t.wSecond, msg);
        fclose(f);
    }
}

void init() {
    if (PLAYER::GET_MAX_WANTED_LEVEL() == 0) PLAYER::SET_MAX_WANTED_LEVEL(kDefaultMaxWanted);
}

void tick() {
    const ULONGLONG now = GetTickCount64();
    if (!g_onDuty || now - g_lastGuard < 500) return;  // the game's scripts set these back now and then
    g_lastGuard = now;
    policeOff();
}

bool goOnDuty(int i, int car) {
    if (i < 0 || i >= static_cast<int>(kStations.size()) || car < 0 || car >= static_cast<int>(kCars.size())) return false;
    const Station& s = kStations[static_cast<size_t>(i)];
    log("going on duty: %s, %s", s.agency, s.place);
    showNotification("Leonida First Response: heading to the station, this can take up to half a minute...");
    const bool uniform = wearUniform(s);
    if (!uniform) showNotification("No uniform could be loaded (see LeonidaFR.log)");
    if (!teleportTo(s.x, s.y)) {
        showNotification("Couldn't reach the station: ground didn't load. Try again.");
        if (uniform) goOffDuty();
        return false;
    }
    if (!bringCar(kCars[static_cast<size_t>(car)])) showNotification("No patrol car could be brought here (see LeonidaFR.log)");
    g_maxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me());
    policeOff();
    g_onDuty = true;
    const std::string msg = std::string("On duty: ") + s.agency + ", " + s.place;
    showNotification(msg.c_str());
    return true;
}

void goOffDuty() {
    if (g_ownOutfit) {
        if (!outfitApply(me(), g_ownOutfit)) log("off duty: own outfit failed to apply");
        outfitRelease(g_ownOutfit);
        g_ownOutfit = 0;
    }
    if (g_uniform) { outfitRelease(g_uniform); g_uniform = 0; }
    if (g_onDuty) {
        PLAYER::SET_MAX_WANTED_LEVEL(g_maxWanted > 0 ? g_maxWanted : kDefaultMaxWanted);
        PLAYER::SET_POLICE_IGNORE_PLAYER(me(), FALSE);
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
