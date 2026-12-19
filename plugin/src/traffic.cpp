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
        fn(entity, h, 0);  // 0: only looks it up; making new ones (2) for everything filled one of the game's pools for ViceHook's author
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    out->a = h[0], out->b = h[1];
    return true;
}

// ViceHook's memRead asks Windows about the memory before every read, and Windows walks the whole block it is in: 30 ms
// for 512 MB, measured. Three of those a frame were this mod's 20 ms. A copy that survives a bad address is enough.
bool copy(uint64_t from, void* to, size_t n) {
    if (from < 0x10000) return false;
    __try {
        memcpy(to, reinterpret_cast<const void*>(from), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

constexpr Hash kCops = 0xA49E591C;  // joaat("COP"), the police's relationship group
constexpr double kSliceMs = 0.15;   // the most a frame pays for looking around

struct Scan {
    const char *name, *pattern;
    int disp;             // where in the pattern the pool's relative address is
    float range;
    ULONGLONG everyMs;    // from one look's end to the next one's start
    uint8_t* pool = nullptr;
    ULONGLONG askedAt = 0, doneAt = 0, loggedAt = 0;
    bool running = false;
    uint32_t slot = 0;
    int frames = 0, used = 0;
    std::vector<uint32_t> flags;
    std::vector<Entity> found, ready;
};
Scan g_vehicles{"vehicles", "48 8B 0D ? ? ? ? 4C 89 C7 89 D0 25 FF FF 01 00 4C 8B 41 28 45 8B", 3, kVehicleRange, 200};
Scan g_officers{"officers", "48 83 EC 28 E8 ? ? ? ? 48 8B 0D ? ? ? ? 2B 41 10 89 C1 C1 F9 1F", 12, kOfficerRange, 1000};
Scan g_people{"people", g_officers.pattern, g_officers.disp, kPeopleRange, 1000};
Vector3 g_peopleAt;  // the middle of where people are looked for
uint8_t* g_handle = nullptr;

double nowMs() {
    static const double perMs = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return static_cast<double>(f.QuadPart) / 1000.0; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / perMs;
}

// Only a single match counts: more, or none, is a game build these patterns don't know.
uint8_t* only(const char* pattern) {
    int n = 0;
    uint8_t* at = static_cast<uint8_t*>(patternFind(pattern, &n));
    return n == 1 ? at : nullptr;
}

bool readPool(const Scan& s, Pool* p) {
    uint64_t header = 0;
    return s.pool && g_handle && copy(reinterpret_cast<uint64_t>(s.pool), &header, 8) && copy(header, p, sizeof(*p)) && p->storage >= 0x10000 &&
           p->stride >= 0x40 && p->stride <= 0x4000 && p->capacity && p->capacity <= 65536 && p->mask;
}

// For when the pool can't be read: the game's own list of vehicles near the player, about 60 m, as others measured. The native writes the address of an
// array of handles; its layout isn't documented, so every 8 bytes are tried.
void fromGame(std::vector<Entity>* out) {
    alignas(16) uint64_t list[2] = {};
    PED::GET_PED_NEARBY_VEHICLES(PLAYER::PLAYER_PED_ID(), reinterpret_cast<Any>(list));
    uint64_t cells[128] = {};
    if (!copy(list[0], cells, sizeof(cells))) return;
    for (size_t i = 0; i + 1 < 128; ++i) {
        Entity e;
        e.a = cells[i], e.b = cells[i + 1];
        if (usable(e) && std::find(out->begin(), out->end(), e) == out->end()) out->push_back(e);
    }
}

void step(Scan& s, Vector3 my, double until) {
    const ULONGLONG now = GetTickCount64();
    if (!s.running) {
        if (now - s.askedAt > 2000 || now - s.doneAt < s.everyMs) return;
        s.running = true, s.slot = 0, s.frames = s.used = 0, s.found.clear();
    }
    ++s.frames;
    const bool vehicles = &s == &g_vehicles;
    const auto close = [&](const Entity& e) {
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        return std::hypot(p.x - my.x, p.y - my.y) < s.range;
    };
    Pool p{};
    bool read = readPool(s, &p);
    if (read) {
        s.flags.resize(p.capacity);  // read again every frame: a slot may have been emptied since the last one
        read = copy(p.slots, s.flags.data(), s.flags.size() * 4);
    }
    if (read) {
        int done = 0;  // always a few, so that a slow frame still gets somewhere
        for (; s.slot < p.capacity; ++s.slot) {
            if ((s.flags[s.slot] & p.mask) != p.mask) continue;
            if (++done > 8 && nowMs() > until) return;  // the rest next frame
            ++s.used;
            Entity e;
            if (!handleOf(reinterpret_cast<HandleOf>(g_handle), p.storage + static_cast<uint64_t>(s.slot) * p.stride, &e) || !usable(e)) continue;
            if (close(e) && (&s != &g_officers || PED::GET_PED_RELATIONSHIP_GROUP_HASH(e) == kCops)) s.found.push_back(e);
        }
    } else if (vehicles) {
        std::vector<Entity> all;
        fromGame(&all);
        for (const Entity& e : all)
            if (ENTITY::DOES_ENTITY_EXIST(e) && ENTITY::IS_ENTITY_A_VEHICLE(e) && close(e)) s.found.push_back(e);
    }
    s.ready.swap(s.found);
    s.running = false, s.doneAt = now;
    if (now - s.loggedAt > 60000) {
        s.loggedAt = now;
        duty::log("traffic: %s %s, %d slots used, %d within %.0f m, over %d frames", s.name, read ? "read" : "NOT read", s.used, static_cast<int>(s.ready.size()), s.range, s.frames);
    }
}

}  // namespace

void init() {
    for (Scan* s : {&g_vehicles, &g_officers, &g_people}) {
        uint8_t* at = only(s->pattern);
        int32_t d = 0;
        if (at && memRead(at + s->disp, &d, 4)) s->pool = at + s->disp + 4 + d;
    }
    g_handle = only("41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E");
    duty::log("traffic: vehicles %d, people %d, handles %d found", g_vehicles.pool != nullptr, g_officers.pool != nullptr, g_handle != nullptr);
}

void tick() {
    const Vector3 my = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
    const double until = nowMs() + kSliceMs;
    Scan* const all[] = {&g_vehicles, &g_officers, &g_people};
    static int turn = 0;  // who goes first, so that none starves the others
    turn = (turn + 1) % 3;
    for (int i = 0; i < 3 && (i == 0 || nowMs() < until); ++i) {
        Scan& s = *all[(turn + i) % 3];
        step(s, &s == &g_people ? g_peopleAt : my, until);
    }
}

const std::vector<Vehicle>& vehicles() { return g_vehicles.askedAt = GetTickCount64(), g_vehicles.ready; }
const std::vector<Ped>& people(Vector3 around) { return g_people.askedAt = GetTickCount64(), g_peopleAt = around, g_people.ready; }
const std::vector<Ped>& officers() { return g_officers.askedAt = GetTickCount64(), g_officers.ready; }

}  // namespace traffic
