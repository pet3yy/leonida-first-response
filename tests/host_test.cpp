// host.cpp against a pretend VISE and game: the tasks that make and give things, the hook's address, the greeting.
#define VICEHOOK_BUILDING  // the functions of main.h are defined here
#include "../plugin/src/host.cpp"

#include <cstdio>

// The game's memory as the task route reads it
static uint64_t g_heap[0x400], g_block0[0x400], g_context[2], g_vtable[8], g_program[0x40], g_types[3][17], g_ranges[3], g_module[8], g_slots[4], g_taskMem[8];
static int g_frames = 0, g_doneAfter = 3, g_unpins = 0;
static uint64_t g_rva = 0;
static bool g_armed = false, g_heldWhileRunning = true;
static uint64_t programOf(uint64_t) { return reinterpret_cast<uint64_t>(g_program); }
static void pin(void* holder, uint64_t task) { *static_cast<uint32_t*>(holder) = 2u << 4 | 1u, g_slots[2] = task | 1ull << 56; }
static void unpin(void*, uint64_t) { ++g_unpins; if (reinterpret_cast<uint8_t*>(g_taskMem)[0x12] < 5) g_heldWhileRunning = false; }
template <class T> static uint64_t addr(T* p) { return reinterpret_cast<uint64_t>(p); }
static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (printf("FAILED line %d: %s\n", __LINE__, #x), void(++g_failed)))

static Vector3 at(float x, float y) { Vector3 v; v.x = x, v.y = y, v.z = 1.f; return v; }

namespace duty { void log(const char*, ...) {} }
void leonidaShutdown() {}

static uint64_t g_id, g_args[32], g_ret[16];
static int g_n;
VH_API void nativeInit(uint64_t id) { g_id = id, g_n = 0; }
VH_API void nativePush64(uint64_t c) { g_args[g_n++] = c; }
static uint64_t g_made[32];
VH_API uint64_t* nativeCall() {
    memset(g_ret, 0, sizeof(g_ret));
    if (g_id == 0x770BD74372134FD0ull) return g_ret[0] = g_armed, g_ret;
    if (g_id == 0x37B27ED0E86B4B03ull) return g_ret;
    memcpy(g_made, g_args, sizeof(g_made)), g_frames = 0, g_ret[0] = addr(g_taskMem);
    memset(g_taskMem, 0, sizeof(g_taskMem)), reinterpret_cast<uint8_t*>(g_taskMem)[0x12] = 3;
    return g_ret;
}
VH_API void scriptWait(DWORD) { if (++g_frames == g_doneAfter) reinterpret_cast<uint8_t*>(g_taskMem)[0x12] = 5, g_taskMem[5] = 0x1234, g_taskMem[6] = 7; }
VH_API void* getGameBase() { return GetModuleHandleW(nullptr); }
VH_API int hookInstall(HMODULE, void*, void*, void**, const void*, int) { return -1; }
VH_API void* patternFind(const char* p, int* n) { *n = 1; return strstr(p, "EC 38") ? reinterpret_cast<void*>(&pin) : reinterpret_cast<void*>(&unpin); }
VH_API BOOL spawnPed(uint64_t, Vector3, float, Ped*) { return FALSE; }
VH_API BOOL giveWeapon(Ped, uint32_t) { return TRUE; }
VH_API BOOL spawnVehicle(uint64_t, Vector3, float, Vehicle*) { return FALSE; }

static vise_status_t VISE_CALL invoke(void*, uint64_t, vise_native_ctx_v1*) { return VISE_OK; }
static vise_status_t VISE_CALL image(void*, vise_target_image_info_v1* i) { i->base_address = 0x140000000ull; return VISE_OK; }
static vise_status_t VISE_CALL addHook(void*, const vise_hook_desc_v1* d, vise_handle_t* h) { g_rva = d->target_rva, h->id = 1; return VISE_OK; }

int main() {
    vise_host_api_v1 api{};
    vise_plugin_info_v1 info{};
    api.size = sizeof(api), api.abi_major = 1, api.abi_minor = 5;
    api.invoke_native = invoke, api.target_image = image, api.register_hook = addHook;
    CHECK(vise_plugin_init(&api, &info) == VISE_ERR_ABI_MISMATCH);  // no hooks yet
    api.abi_minor = 10;
    CHECK(vise_plugin_init(&api, &info) == VISE_OK && info.abi_minor <= api.abi_minor && info.size == sizeof(info));

    const uint64_t types[3] = {0x50C400F33D4A0D55ull, 0xB160382E3F59FF92ull, 0x8DD851918FCDCCA4ull};
    for (int i = 0; i < 3; ++i) g_types[i][2] = types[i];
    g_vtable[4] = addr(&programOf), g_context[0] = addr(g_vtable), g_module[6] = addr(g_types);
    g_ranges[0] = addr(g_module), g_ranges[2] = 500ull | 503ull << 32;
    reinterpret_cast<uint32_t*>(g_program)[0x51] = 1, g_program[0x29] = addr(g_ranges);
    g_block0[0x1470 / 8] = addr(g_heap), g_block0[0x1478 / 8] = addr(g_context);
    g_heap[0x1610 / 8] = addr(g_slots), reinterpret_cast<uint32_t*>(g_heap)[0x161C / 4] = 8;
    host::g_block = [](int slot) { return slot == 37 ? addr(g_block0) : 0ull; };

    Entity e{};
    CHECK(host::spawnVehicle(99, at(3, 4), 1.5f, &e) && e.a == 0x1234 && e.b == 7);
    float f[3];
    memcpy(f, &g_made[4], 12);
    CHECK(g_made[0] == 99 && f[0] == 3.f && f[1] == 4.f && f[2] == 1.f && g_made[13] == 501 && g_made[10] == 0xBF80000000000000ull);
    CHECK(host::spawnPed(98, at(5, 6), 0.f, &e) && e.a == 0x1234 && g_made[0] == 98 && g_made[13] == 500);
    CHECK(!host::giveWeapon(e, 0xABCD));  // taken, but it never arrives
    g_armed = true;
    CHECK(host::giveWeapon(e, 0xABCD) && g_made[0] == e.a && g_made[4] == 0xABCD && g_made[9] == 502);
    CHECK(g_unpins == 4 && g_heldWhileRunning);
    g_block0[0x1478 / 8] = 0;  // no script in sight: refused, not crashed
    CHECK(!host::spawnVehicle(99, at(0, 0), 0.f, &e) && !e.valid());

    void* original = nullptr;
    CHECK(host::hook(nullptr, reinterpret_cast<void*>(0x140001230ull), &original, &original) && g_rva == 0x1230);
    CHECK(host::ending() && !host::ending());
    puts(g_failed ? "host_test: FAILED" : "host_test: ok");
    return g_failed;
}
