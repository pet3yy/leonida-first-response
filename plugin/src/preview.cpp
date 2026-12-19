#include "preview.h"

#include "hash64.h"
#include "host.h"
#include "natives.h"
#include "ui.h"
#include "world.h"

#include <cmath>

namespace preview {
namespace {

using world::v3;
constexpr float kAway = 14.f, kFov = 30.f, kDown = 0.20f;  // metres, degrees, radians

duty::PatrolCar g_want{}, g_kind{}, g_failed{};  // a null model: none
Vehicle g_car{};
Vector3 g_spot;
ULONGLONG g_since = 0;
int g_cam = 0;

bool same(const duty::PatrolCar& a, const duty::PatrolCar& b) { return a.model == b.model && a.livery == b.livery; }
void remove(Vehicle& v) {
    if (v.valid() && ENTITY::DOES_ENTITY_EXIST(v)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&v));
    v = Vehicle{};
}

}  // namespace

void work() {
    if (!g_want.model) {
        if (g_car.valid()) remove(g_car);
        g_kind = g_failed = {};
        return;
    }
    if (same(g_want, g_kind) || same(g_want, g_failed) || GetTickCount64() - g_since < 250) return;  // not for each one scrolled past
    const duty::PatrolCar c = g_want;
    alignas(16) Vehicle v{};
    if (!host::spawnVehicle(vm::name64(c.model), v3(g_spot.x, g_spot.y, g_spot.z + 30.f), 0.f, &v)) {  // dressed out of sight
        g_failed = c;
        return duty::log("preview: no %s", c.model);
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(v, TRUE);
    ENTITY::SET_ENTITY_COLLISION(v, FALSE, FALSE, FALSE);
    duty::finishPoliceCar(v, c);
    if (!same(g_want, c)) return remove(v);
    remove(g_car);
    ENTITY::SET_ENTITY_COORDS(v, g_spot, FALSE, FALSE, FALSE, FALSE, -1.f);
    g_car = v, g_kind = c;
}

void tick(const duty::PatrolCar* want) {
    static float turn = 0.f;
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    if (want && !g_want.model) {
        const Vector3 p = world::at(world::me());
        g_spot = v3(p.x, p.y, p.z + 300.f);  // above every roof
    }
    if (!want) g_want = {};
    else if (!same(*want, g_want)) g_want = *want, g_since = now;

    if (!want || !g_car.valid() || !ENTITY::DOES_ENTITY_EXIST(g_car)) {
        if (g_cam && !want) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0), CAM::DESTROY_CAM(g_cam, FALSE), g_cam = 0;
        if (!want) return;
    }
    // the middle of what the menu leaves free, in window heights from the middle of the window
    const float mid = (0.9f - ui::edge() + std::min(ui::aspect(), 16.f / 9.f) / 2.f) / 2.f;
    if (!g_cam && g_car.valid()) {
        const float side = kAway * mid * 2.f * std::tan(kFov * 0.00872665f);  // it looks north, past the car
        g_cam = CAM::CREATE_CAMERA_WITH_PARAMS(0x019286A9 /* joaat("DEFAULT_SCRIPTED_CAMERA") */,
                                               v3(g_spot.x - side, g_spot.y - kAway * std::cos(kDown), g_spot.z + 0.2f + kAway * std::sin(kDown)), v3(-kDown, 0.f, 0.f), kFov, TRUE, 2);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    }
    if (g_car.valid()) {
        turn = std::fmod(turn + 0.0005f * static_cast<float>(std::min<ULONGLONG>(now - last, 100)), 6.2831853f);
        ENTITY::SET_ENTITY_HEADING(g_car, turn);
        for (const float x : {-5.f, 5.f}) GRAPHICS::DRAW_LIGHT_WITH_RANGE(v3(g_spot.x + x, g_spot.y - 6.f, g_spot.z + 4.f), 255, 246, 226, 16.f, 12.f);  // for the night
    }
    last = now;
    ui::label(want->name, mid, 0.760f, 0.036f, ui::kWhite, ui::kCentre);
    if (same(*want, g_failed)) ui::label("NO PREVIEW OF THIS CAR", mid, 0.795f, 0.018f, ui::kDim, ui::kCentre);
    else if (!same(*want, g_kind)) ui::label("LOADING", mid, 0.795f, 0.018f, ui::kAmber, ui::kCentre);
}

}  // namespace preview
