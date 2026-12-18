// Small shorthands for the people and cars the mod has in hand. Script thread only.
#pragma once
#include "natives.h"

#include <cmath>

namespace world {

constexpr int kNormalDriving = 786603;                        // GTA V's "drive normally" flags; unconfirmed for this game
constexpr int kNoRedLights = kNormalDriving & ~128;           // the same without stopping at red lights
constexpr int kRush = (kNoRedLights & ~3) | 4 | 16;           // police in a hurry: around the other cars, not waiting behind them

inline Ped me() { return PLAYER::PLAYER_PED_ID(); }
inline Vector3 v3(float x, float y, float z) { Vector3 v; v.x = x, v.y = y, v.z = z; return v; }
inline Vector3 at(Entity e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
inline bool there(Entity e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
inline float apart(Vector3 p, Vector3 q) { return std::hypot(p.x - q.x, p.y - q.y); }
inline float apart(Entity a, Entity b) { return apart(at(a), at(b)); }
inline bool seatedIn(Ped p, Vehicle v) { return PED::IS_PED_IN_VEHICLE(p, v, FALSE, FALSE, FALSE) != FALSE; }
inline bool onFoot() { return !PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE); }
inline bool down(Ped p) { return PED::IS_PED_DEAD_OR_DYING(p, TRUE) != FALSE; }
inline void keep(Entity e) { ENTITY::SET_ENTITY_AS_MISSION_ENTITY(e, TRUE, TRUE); }
inline void letGo(Entity& e) {
    if (there(e)) ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&e));
    e = Entity{};
}
inline void remove(Entity& e) {
    if (there(e)) keep(e), ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    e = Entity{};
}
// The ped only does what it is told: no fleeing from the police car, no wandering off.
inline void obey(Ped p, bool on) {
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, on);
    PED::SET_PED_KEEP_TASK(p, on);
}
// Within STRAIGHT metres the car leaves the lane and heads right for the spot; -1: the game's own choice.
inline void drive(Ped driver, Vehicle v, Vector3 to, float speed, int style = kNormalDriving, float reach = 3.f, float straight = -1.f) {
    TASK::TASK_VEHICLE_DRIVE_TO_COORD(driver, v, to, speed, 1, 0, style, reach, straight);
}
// The road nearest to NEAR_, at most LIMIT metres off. FALSE: none, or the roads there aren't loaded yet.
inline bool road(Vector3 near_, float limit, Vector3* spot, float* heading) {
    alignas(16) Vector3 node{};
    alignas(16) float h[4] = {};
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(near_, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(h), 1, 3.f, FALSE) || apart(node, near_) > limit)
        return false;
    *spot = node, *heading = h[0];
    return true;
}

}  // namespace world
