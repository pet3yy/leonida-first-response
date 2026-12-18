#include "pointer.h"

#include "duty.h"
#include "hud.h"
#include "natives.h"
#include "neonmenu.h"

#include <cmath>

namespace pointer {
namespace {

constexpr float kPi = 3.14159265f, kNearCar = 12.f;  // this close to the patrol car it needs no pointer
bool g_marked = false;

}  // namespace

void tick() {
    const bool marked = g_marked;
    g_marked = false;
    const Vehicle car = duty::patrolCar();
    if (marked || !car.valid() || nm::isOpen() || !ENTITY::DOES_ENTITY_EXIST(car)) return;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return;
    const Vector3 a = ENTITY::GET_ENTITY_COORDS(car, FALSE), b = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    if (std::hypot(a.x - b.x, a.y - b.y) < kNearCar) return;
    mark(car, "PATROL CAR");
    g_marked = false;
}

void mark(Entity e, const char* text) { mark(ENTITY::GET_ENTITY_COORDS(e, FALSE), text, e); }

void mark(Vector3 to, const char* text, Entity what) {
    if (g_marked) return;  // the first one this frame stays
    g_marked = true;
    const Vector3 my = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
    const float dx = to.x - my.x, dy = to.y - my.y, yaw = CAM::GET_GAMEPLAY_CAM_ROT(2).z;  // radians
    const float want = std::atan2(dx * std::cos(yaw) + dy * std::sin(yaw), dy * std::cos(yaw) - dx * std::sin(yaw));

    // turns there smoothly, the short way round; starts right for something new
    static Entity last;
    static float shown = 0.f;
    static ULONGLONG at = 0;
    const ULONGLONG now = GetTickCount64();
    if (what != last || now - at > 500) shown = want;
    else shown += std::remainder(want - shown, 2.f * kPi) * (1.f - std::exp(-static_cast<float>(now - at) / 70.f));
    last = what, at = now;
    hud::guide(text, shown, std::hypot(dx, dy));
}

}  // namespace pointer
