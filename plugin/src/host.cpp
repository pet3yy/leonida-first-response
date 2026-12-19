#include "host.h"

#include "duty.h"
#include "natives.h"
#include "vise/vise.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <intrin.h>
#include <initializer_list>

namespace {
std::atomic<const vise_host_api_v1*> g_vise{nullptr};
std::atomic<bool> g_ended{false};

vise_str_view_t view(const char* s) { return {s, strlen(s)}; }
}  // namespace

void leonidaShutdown();  // plugin.cpp

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    // 1.6 brought hooks, the newest thing used here; nothing later is asked for, so older VISEs do too
    constexpr size_t kNeeded = offsetof(vise_host_api_v1, unregister_hook) + sizeof(void*);
    if (!info) return VISE_ERR_INVALID_ARG;
    if (!api || api->abi_major != 1 || api->abi_minor < 6 || api->size < kNeeded) return VISE_ERR_ABI_MISMATCH;
    info->size = sizeof(*info);
    info->abi_major = 1, info->abi_minor = 6;
    info->name = view("Leonida First Response"), info->version = view("0.2.0"), info->author = view("LeonidaFR");
    g_vise = api;
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1*) { leonidaShutdown(); }

namespace host {
namespace {

// Under VISE things are made and given as ViceHook does it (src/spawn.cpp, MIT License): the game's own natives start a
// task, and the finished task holds the very entity. VISE's own way to make a car gives nothing back: one that was looked
// for afterwards wasn't found, and stood there without its police kit (Dec 18).
constexpr uint64_t kPedTask = 0x50C400F33D4A0D55ull, kVehicleTask = 0xB160382E3F59FF92ull, kGiveTask = 0x8DD851918FCDCCA4ull;

bool copy(uint64_t from, void* to, size_t n) {
    if (from < 0x10000) return false;
    __try {
        memcpy(to, reinterpret_cast<const void*>(from), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
template <class T> T get(uint64_t at) {
    T v{};
    return copy(at, &v, sizeof(v)) ? v : T{};
}

bool inGame(uint64_t p) {
    static const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    static const uint64_t size = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew)->OptionalHeader.SizeOfImage;
    return p >= base && p < base + size;
}

// The game's memory for this thread is in one of the thread's storage slots; which one differs per layer.
uint64_t ownBlock(int slot) { return get<uint64_t>(__readgsqword(0x58) + static_cast<uint64_t>(slot) * 8); }
uint64_t (*g_block)(int) = ownBlock;  // a test puts its own here

struct Script { uint64_t program, heap; };
bool scriptIn(int slot, Script* s) {
    const uint64_t block = g_block(slot), context = get<uint64_t>(block + 0x1478), table = get<uint64_t>(context);
    const uint64_t program = inGame(table) ? get<uint64_t>(table + 0x20) : 0;
    if (!inGame(program)) return false;
    __try {
        s->program = reinterpret_cast<uint64_t (*)(uint64_t)>(program)(context);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    s->heap = get<uint64_t>(block + 0x1470);
    return s->heap && get<uint32_t>(s->program + 0x144);
}
bool script(Script* s) {
    static int known = 0;
    for (int i = 0; i < 128; ++i)
        if (scriptIn((known + i) % 128, s)) return known = (known + i) % 128, true;
    return false;
}

// The number the running script program has for a type of task. Its ranges of types: 24 bytes each {module, ?, first
// number, end}; a module's types: 136 bytes each, the type's hash at +0x10.
uint32_t tokenOf(uint64_t program, uint64_t type) {
    static struct { uint64_t program, type; uint32_t token; } known[3];
    static int next = 0;
    for (const auto& k : known)
        if (k.program == program && k.type == type) return k.token;
    struct Range { uint64_t module, unused; uint32_t first, end; };
    static uint8_t types[136 * 256];
    const uint64_t ranges = get<uint64_t>(program + 0x148);
    for (uint32_t i = 0, n = std::min(get<uint32_t>(program + 0x144), 64u); i < n; ++i) {
        const Range r = get<Range>(ranges + i * sizeof(Range));
        const uint64_t at = get<uint64_t>(r.module + 0x30);
        for (uint32_t t = r.first; t < r.end && r.end - r.first < 200000;) {
            const uint32_t some = std::min(r.end - t, 256u);
            if (!copy(at + (t - r.first) * 136ull, types, some * 136ull)) break;
            for (uint32_t k = 0; k < some; ++k)
                if (*reinterpret_cast<uint64_t*>(types + k * 136 + 0x10) == type) {
                    known[next] = {program, type, t + k}, next = (next + 1) % 3;
                    return t + k;
                }
            t += some;
        }
    }
    return 0;
}

bool engine(void* fn, void* holder, uint64_t task) {
    __try {
        reinterpret_cast<void (*)(void*, uint64_t)>(fn)(holder, task);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Calls one of the game's natives that start a task, and waits until it is done. CELLS ends with the place for the
// task's number. OUT: the entity it made, or null for a task that makes none.
bool run(const char* what, uint64_t native, std::initializer_list<uint64_t> cells, std::initializer_list<uint64_t> types, Entity* out) {
    if (out) *out = Entity{};
    static int pins = 0, unpins = 0;
    static void* const pin = patternFind("41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ? ? ? ?", &pins);
    static void* const unpin = patternFind("41 57 41 56 41 54 56 57 53 48 83 EC 28 83 39 00 48 89 CE", &unpins);
    Script s{};
    if (pins != 1 || unpins != 1 || !script(&s)) return duty::log("host: %s: can't be made here (%d %d found, script %d)", what, pins, unpins, s.program != 0), false;
    uint32_t token = 0;
    for (const uint64_t type : types) token = token ? token : tokenOf(s.program, type);
    if (!token) return duty::log("host: %s: the running script has no such task", what), false;

    nativeInit(native);
    for (const uint64_t c : cells) nativePush64(c);
    nativePush64(token);
    const uint64_t task = nativeCall()[0];
    alignas(16) uint32_t holder[8] = {};  // keeps the game from clearing the task away; it may still move it
    if (task < 0x10000 || !engine(pin, holder, task) || !holder[0]) return duty::log("host: %s: the game started no task", what), false;
    for (const ULONGLONG end = GetTickCount64() + 10000; GetTickCount64() < end; WAIT(0)) {
        Script now{};
        if (!script(&now) || now.heap != s.heap) continue;  // the holder means nothing in another script's memory
        const uint64_t slot = get<uint64_t>(s.heap + 0x1610) + ((holder[0] >> 4) & 0xFFFFFF) * static_cast<uint64_t>(get<uint32_t>(s.heap + 0x161C));
        const uint64_t at = get<uint64_t>(slot) & 0x00FFFFFFFFFFFFFFull;
        const uint8_t state = get<uint8_t>(at + 0x12);  // 3 running, 5 done
        if (state < 5) continue;
        const uint64_t error = get<uint64_t>(at + 0x20);
        const Entity made = get<Entity>(at + 0x28);
        engine(unpin, holder, 0);  // only now: letting go of a running task wrecks the script's memory
        if (state != 5 || error || (out && !made.valid())) return duty::log("host: %s: the game refused it (%d)", what, state), false;
        if (out) *out = made;
        return true;
    }
    return duty::log("host: %s: not done after 10 s", what), false;  // stays held, a small leak
}

struct Place { uint64_t xy, z, heading; };
Place place(Vector3 pos, float heading) {
    Place p{};
    memcpy(&p.xy, &pos.x, 8), memcpy(&p.z, &pos.z, 4), memcpy(&p.heading, &heading, 4);
    return p;
}

bool isOutfit(uint32_t c) { return c && (c & 0xFFFF) != 0xFFFF; }

}  // namespace

void init() {
    for (const ULONGLONG end = GetTickCount64() + 5000; !g_vise && GetModuleHandleW(L"vise_core.dll") && GetTickCount64() < end;) WAIT(0);
    duty::log("host: %s", g_vise ? "VISE" : "ViceHook");
}

bool ending() { return !g_ended.exchange(true); }

bool hook(HMODULE module, void* at, void* detour, void** original) {
    const vise_host_api_v1* api = g_vise;
    if (!api) return hookInstall(module, at, detour, original, nullptr, 0) > 0;
    vise_target_image_info_v1 image{};
    image.size = sizeof(image);
    vise_hook_desc_v1 d{};
    d.size = sizeof(d), d.detour = detour, d.original = original;
    vise_status_t s = api->target_image(api->ctx, &image);
    if (s == VISE_OK) {
        d.target_rva = reinterpret_cast<uint64_t>(at) - image.base_address;
        vise_handle_t h{};
        for (int i = 0; i < 100 && (s = api->register_hook(api->ctx, &d, &h)) == VISE_ERR_UNAVAILABLE; ++i) WAIT(0);  // a thread was in it
    }
    if (s != VISE_OK) duty::log("host: hook refused: %s", vise_status_name(s));
    return s == VISE_OK;
}

bool spawnPed(uint64_t model, Vector3 pos, float heading, Ped* out) {
    if (!g_vise) return ::spawnPed(model, pos, heading, out) != FALSE;
    const Place p = place(pos, heading);
    if (!run("ped", 0x84FAC91ED5FE7B56ull, {model, p.xy, p.z, p.heading, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0}, {kPedTask}, out)) return false;
    ENTITY::SET_ENTITY_VISIBLE(*out, TRUE);  // made hidden
    return true;
}
bool spawnVehicle(uint64_t model, Vector3 pos, float heading, Vehicle* out) {
    if (!g_vise) return ::spawnVehicle(model, pos, heading, out) != FALSE;
    const Place p = place(pos, heading);
    return run("car", 0xE964952958DEF7B3ull, {model, 0, 0, 0xFFFFFFFF00000000ull, p.xy, p.z, p.heading, 0x10100, 0, 0, 0xBF80000000000000ull, 0, 0}, {kVehicleTask}, out);
}

bool giveWeapon(Ped ped, uint32_t weapon) {
    if (!g_vise) return ::giveWeapon(ped, weapon) != FALSE;
    // the request: the weapon, as many as is usual for the ped, the reason joaat("Default")
    if (!run("weapon", 0xF6B90B9A3B4F8493ull, {ped.a, ped.b, 0, 0, weapon, 0xFFFFFFFF00000002ull, 0xE4DF46D500000000ull, 0, 0}, {kGiveTask, kVehicleTask}, nullptr)) return false;
    for (const ULONGLONG end = GetTickCount64() + 1500; !WEAPON::HAS_PED_GOT_WEAPON(ped, weapon, 0, FALSE); WAIT(0))
        if (GetTickCount64() > end) return duty::log("host: weapon %08X: given, never arrived", weapon), false;
    return true;
}

// Outfits as ViceHook does them (src/spawn.cpp, MIT License), which has the way from VISE: a collection the game fills
// from a ped; its look is loaded, then put on.
uint32_t outfitSave(Ped ped) {
    const uint32_t c = vh::invoke<uint32_t>(0xF3C87E2F9F2FF6B1ull);
    if (!isOutfit(c)) return duty::log("host: no outfit from the game"), 0;
    if (vh::invoke<bool>(0xB50C7619AE6B8700ull, ped, c)) return c;
    outfitRelease(c);
    return duty::log("host: the game did not copy the outfit"), 0;
}

void outfitRelease(uint32_t outfit) {
    if (isOutfit(outfit)) vh::invoke<void>(0x8D7FC24751107432ull, outfit);
}

bool outfitApply(Ped ped, uint32_t outfit) {
    if (!isOutfit(outfit)) return false;
    static int found = 0;
    // bool request(collection, owner, onLoaded, onFailed): owner 6 as the game's scripts pass it, a callback is 32 bytes
    static const auto request = reinterpret_cast<bool (*)(uint32_t, uint8_t, const void*, const void*)>(
        patternFind("41 56 56 57 53 48 81 EC 98 00 00 00 89 CE 48 8D 0D ? ? ? ? 4D 89 CE 4C 89 C7 89 D3 E8 ? ? ? ? 89 F1 E8 ? ? ? ? "
                    "48 85 C0 74 ? 80 78 7B 01", &found));
    if (!request || found != 1) return duty::log("host: outfits: not in this game version (%d found)", found), false;
    alignas(32) static const uint8_t none[32] = {};
    const bool asked = request(outfit, 6, none, none);  // also false for one that was loaded before
    struct Look { uint64_t a; uint32_t b, pad; };
    Look look = vh::invoke<Look>(0xAFA09F8BEEEE7FB7ull, outfit);
    look.pad = 0;  // the game leaves it as it was
    for (const ULONGLONG end = GetTickCount64() + (asked ? 5000 : 1000); !vh::invoke<bool>(0xFCB8DFE9665755DBull, look); WAIT(0))
        if (GetTickCount64() > end) return duty::log("host: outfit %08X did not load", outfit), false;
    return vh::invoke<bool>(0x33E80177B03DA5B6ull, ped, look, 0);
}

}  // namespace host
