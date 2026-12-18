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

bool g_onDuty = false;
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
    // Collision that loaded from 150 m up can stop short of the ground: stay frozen until it reads loaded here too.
    loadedAt = 0;
    for (const ULONGLONG end = GetTickCount64() + 5000; GetTickCount64() < end; WAIT(0)) {
        STREAMING::REQUEST_COLLISION_AT_COORD(ENTITY::GET_ENTITY_COORDS(p, FALSE));
        const ULONGLONG now = GetTickCount64();
        loadedAt = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p) ? (loadedAt ? loadedAt : now) : 0;
        if (loadedAt && now - loadedAt >= 500) break;
    }
    ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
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

}  // namespace

const std::vector<Station>& stations() { return kStations; }
bool onDuty() { return g_onDuty; }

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

bool goOnDuty(int i) {
    if (i < 0 || i >= static_cast<int>(kStations.size())) return false;
    const Station& s = kStations[static_cast<size_t>(i)];
    log("going on duty: %s, %s", s.agency, s.place);
    showNotification("Leonida First Response: heading to the station...");
    const bool uniform = wearUniform(s);
    if (!uniform) showNotification("No uniform could be loaded (see LeonidaFR.log)");
    if (!teleportTo(s.x, s.y)) {
        showNotification("Couldn't reach the station: ground didn't load. Try again.");
        if (uniform) goOffDuty();
        return false;
    }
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
    if (g_onDuty) showNotification("Off duty");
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
