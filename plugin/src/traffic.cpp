#include "traffic.h"

#include "duty.h"
#include "natives.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// ViceHook's worldGetAll reads a whole entity pool at once and gives up when any of it is unreadable. Under VODKA it
// always is (Dec 18; the empty slots have no memory behind them, it seems). So the pool is walked here slot by slot.
// Pool layout, the byte patterns and the handle rules: ViceHook, MIT License (src/spawn.cpp, src/patterns.cpp).
namespace traffic {
namespace {

struct Pool {
    uint64_t storage;
    uint32_t stride, capacity, used, reserved;
    uint64_t pages, freeHead, slots;
    uint32_t mask, pad;
};
using HandleOf = void (*)(uint64_t entity, uint64_t* handle, int mode);

bool usable(const Entity& e) {
    for (const uint64_t c : {e.a, e.b})
        if (c == 0 || static_cast<uint32_t>(c) == 0xFFFFFFFFu || c >> 32 == 0xFFFFFFFFu) return false;
    return true;
}

bool handleOf(HandleOf fn, uint64_t entity, Entity* out) {
    alignas(16) uint64_t h[2] = {};
    __try {
        fn(entity, h, 0);  // 0: only looks it up; making new ones filled one of the game's pools for ViceHook's author
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    out->a = h[0], out->b = h[1];
    return true;
}

struct Source {
    const char *name, *pattern;
    int disp;          // where in the pattern the pool's relative address is
    uint8_t* pool;
};
Source g_peds{"people", "48 83 EC 28 E8 ? ? ? ? 48 8B 0D ? ? ? ? 2B 41 10 89 C1 C1 F9 1F", 12, nullptr};
Source g_vehicles{"vehicles", "48 8B 0D ? ? ? ? 4C 89 C7 89 D0 25 FF FF 01 00 4C 8B 41 28 45 8B", 3, nullptr};
uint8_t* g_handle = nullptr;

// Only a single match counts: more, or none, is a game build these patterns don't know.
uint8_t* only(const char* pattern) {
    int n = 0;
    uint8_t* at = static_cast<uint8_t*>(patternFind(pattern, &n));
    return n == 1 ? at : nullptr;
}

// FALSE: the pool can't be read here. *USED: slots taken, with a handle or not.
bool fromPool(const Source& s, std::vector<Entity>* out, int* used) {
    static bool looked = false;
    if (!looked) {
        looked = true;
        for (Source* x : {&g_peds, &g_vehicles}) {
            uint8_t* at = only(x->pattern);
            int32_t d = 0;
            if (at && memRead(at + x->disp, &d, 4)) x->pool = at + x->disp + 4 + d;
        }
        g_handle = only("41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E");
        duty::log("traffic: people %d, vehicles %d, handles %d found", g_peds.pool != nullptr, g_vehicles.pool != nullptr, g_handle != nullptr);
    }
    uint64_t header = 0;
    Pool p{};
    if (!s.pool || !g_handle || !memRead(s.pool, &header, 8) || !memRead(reinterpret_cast<void*>(header), &p, sizeof(p)) || p.storage < 0x10000 ||
        p.stride < 0x40 || p.stride > 0x4000 || !p.capacity || p.capacity > 65536 || !p.mask)
        return false;
    std::vector<uint32_t> flags(p.capacity);
    if (!memRead(reinterpret_cast<void*>(p.slots), flags.data(), flags.size() * 4)) return false;
    for (uint32_t i = 0; i < p.capacity; ++i) {
        if ((flags[i] & p.mask) != p.mask) continue;
        ++*used;
        Entity e;
        if (handleOf(reinterpret_cast<HandleOf>(g_handle), p.storage + static_cast<uint64_t>(i) * p.stride, &e) && usable(e)) out->push_back(e);
    }
    return true;
}

// For when the pool can't be read: the game's own list of vehicles near the player, about 60 m, as others measured. The native writes the address of an
// array of handles; its layout isn't documented, so every 8 bytes are tried.
void fromGame(std::vector<Entity>* out) {
    alignas(16) uint64_t list[2] = {};
    PED::GET_PED_NEARBY_VEHICLES(PLAYER::PLAYER_PED_ID(), reinterpret_cast<Any>(list));
    uint64_t cells[128] = {};
    if (!memRead(reinterpret_cast<void*>(list[0]), cells, sizeof(cells))) return;
    for (size_t i = 0; i + 1 < 128; ++i) {
        Entity e;
        e.a = cells[i], e.b = cells[i + 1];
        if (usable(e) && std::find(out->begin(), out->end(), e) == out->end()) out->push_back(e);
    }
}

}  // namespace

static std::vector<Entity> nearby(const Source& s, float radius) {
    const bool vehicles = &s == &g_vehicles;
    std::vector<Entity> all, close;
    int used = 0;
    const bool read = fromPool(s, &all, &used);
    if (!read && vehicles) fromGame(&all);
    const Vector3 my = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
    for (const Entity& e : all) {
        if (!ENTITY::DOES_ENTITY_EXIST(e) || !(vehicles ? ENTITY::IS_ENTITY_A_VEHICLE(e) : ENTITY::IS_ENTITY_A_PED(e))) continue;
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        if (std::hypot(p.x - my.x, p.y - my.y) < radius) close.push_back(e);
    }
    static ULONGLONG logged[2] = {};
    if (const ULONGLONG now = GetTickCount64(); now - logged[vehicles] > 15000) {
        logged[vehicles] = now;
        duty::log("traffic: %s %s, %d slots used, %d handles, %d within %.0f m", s.name, read ? "read" : "NOT read", used, static_cast<int>(all.size()),
                  static_cast<int>(close.size()), radius);
    }
    return close;
}

std::vector<Vehicle> vehicles(float radius) { return nearby(g_vehicles, radius); }
std::vector<Ped> people(float radius) { return nearby(g_peds, radius); }

}  // namespace traffic
