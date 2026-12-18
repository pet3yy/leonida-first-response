#include "pointer.h"

#include "duty.h"
#include "natives.h"
#include "neonmenu.h"

#include <cmath>
#include <cstdio>

namespace pointer {
namespace {

// An arrowhead at x, y (0..1 of the window) pointing along dx, dy (unit length, y down); size in window heights.
void arrow(float x, float y, float dx, float dy, float size, uint32_t rgba) {
    const float ar = nm::aspect();
    const float shape[4][2] = {{1.f, 0.f}, {-0.8f, 0.8f}, {-0.35f, 0.f}, {-0.8f, -0.8f}};  // tip, wing, notch, wing
    float p[8];
    for (int i = 0; i < 4; ++i) {
        const float a = shape[i][0] * size, b = shape[i][1] * size;
        p[i * 2] = x + (a * dx - b * dy) / ar;
        p[i * 2 + 1] = y + a * dy + b * dx;
    }
    drawPoly(p, 4, rgba);
}

void label(const char* s, float x, float y, float size, uint32_t rgba) {
    drawTextFont(s, x + 0.0015f / nm::aspect(), y + 0.0015f, size, 0x0B0620E0, 1, 2);  // shadow, for bright skies
    drawTextFont(s, x, y, size, rgba, 1, 2);
}

}  // namespace

void tick() {
    const Vehicle car = duty::patrolCar();
    if (!car.valid() || nm::isOpen() || !ENTITY::DOES_ENTITY_EXIST(car)) return;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) && PED::GET_VEHICLE_PED_IS_USING(me, FALSE) == car) return;
    mark(car, "PATROL CAR", 0xFF2E93FF, true);
}

void mark(Entity e, const char* text, uint32_t rgba, bool fromAfar) {
    Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    const Vector3 my = ENTITY::GET_ENTITY_COORDS(PLAYER::PLAYER_PED_ID(), FALSE);
    const float away = std::sqrt((at.x - my.x) * (at.x - my.x) + (at.y - my.y) * (at.y - my.y) + (at.z - my.z) * (at.z - my.z));
    char dist[24];
    if (away < 1000.f) snprintf(dist, sizeof(dist), "%.0f m", away);
    else snprintf(dist, sizeof(dist), "%.1f km", away / 1000.f);

    at.z += 2.2f;
    alignas(16) float sx[4] = {}, sy[4] = {};
    const bool seen = GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(at, reinterpret_cast<Any>(sx), reinterpret_cast<Any>(sy)) != FALSE;
    float x = sx[0], y = sy[0], dx = 0.f, dy = 1.f;
    if (!seen || !(x > 0.02f && x < 0.98f && y > 0.08f && y < 0.96f)) {
        if (!fromAfar) return;
        // Out of view: on a ring round the middle of the screen, up = ahead of the camera. Camera angles are radians.
        const Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD();
        const float yaw = CAM::GET_GAMEPLAY_CAM_ROT(2).z, ex = at.x - cam.x, ey = at.y - cam.y;
        const float right = ex * std::cos(yaw) + ey * std::sin(yaw), ahead = ey * std::cos(yaw) - ex * std::sin(yaw);
        const float len = std::hypot(right, ahead);
        if (!(len > 0.01f)) return;
        dx = right / len, dy = -ahead / len;
        x = 0.5f + dx * 0.34f / nm::aspect(), y = 0.5f + dy * 0.34f;
    }
    const float bob = 0.004f * std::sin(static_cast<float>(GetTickCount64() % 6283) / 160.f);
    const float ax = x + dx * bob / nm::aspect(), ay = y + dy * bob;
    arrow(ax, ay, dx, dy, 0.021f, 0x0B0620E0);
    arrow(ax, ay, dx, dy, 0.016f, rgba);
    label(text, x, y - 0.062f + (fromAfar ? 0.f : 0.018f), 0.018f, 0xFFFFFFFF);
    if (fromAfar) label(dist, x, y - 0.043f, 0.016f, 0x19E6FFFF);
}

}  // namespace pointer
