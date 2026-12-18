// Which thing the player is looking at. Plain geometry, tested by tests/person_test.cpp.
#pragma once
#include <cmath>

namespace aim {

// How far off the middle of the view something DX, DY metres from the camera is; the lowest is the one looked at.
// Below 0: not looked at. YAW: the camera's, in radians, 0 north, anticlockwise. Only left and right count: from the
// chase camera a near car sits low in the view and a far one high. A nearer car wins from one right behind it.
inline float off(float dx, float dy, float yaw, float reach) {
    const float ahead = dy * std::cos(yaw) - dx * std::sin(yaw), side = std::fabs(dx * std::cos(yaw) + dy * std::sin(yaw));
    if (ahead < 3.f || ahead > reach) return -1.f;
    const float edge = side > 1.2f ? (side - 1.2f) / ahead : 0.f;  // 1.2 m: about half a car
    return edge > 0.16f ? -1.f : edge + 0.0015f * ahead;
}

}  // namespace aim
