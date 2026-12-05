#pragma once
// PhysicsWorld: a small, readable rigid-body step. Enough for a platformer or
// a shooter: things fall, land, stop at walls, slide along them, and push each
// other. No rotation, friction or stacking stability; Bullet or Jolt can be
// dropped in behind the same step() call later (see ARCHITECTURE.md).
//
// One step (called from the fixed update, so it behaves the same at any
// frame rate):
//
//   1. integrate   velocity += gravity * dt;  position += velocity * dt
//   2. resolve     for a few iterations: for every overlapping pair, push the
//                  moving body out by the penetration vector (Geometry.h),
//                  and cancel the part of its velocity going into the other
//                  (so it slides along a wall instead of sticking or bouncing)
//   3. report      every overlapping pair, triggers included, as a Contact
//
//   resolving one overlap can cause another (a body squeezed between two
//   crates), so step 2 repeats a few times instead of once.
//
// Who moves: a body with a RigidBody that isn't kinematic. Two dynamic bodies
// each move half the way. Static colliders (no RigidBody) and kinematic bodies
// never move from collisions. Triggers never push anything.

#include "core/Geometry.h"
#include "scene/Scene.h"

#include <vector>

namespace Engine {

struct Contact {
    Entity a;
    Entity b;
    bool trigger = false; // one of them is a trigger: reported, not resolved
    Vec3 normal{0.0f};    // the direction a was pushed (away from b); zero for triggers
};

struct PhysicsSettings {
    Vec3 gravity{0.0f, -18.0f, 0.0f}; // stronger than Earth's 9.8: games feel floaty otherwise
    int iterations = 4;
    float maxSpeed = 60.0f; // m/s; a cap so a bug can't launch things to infinity
    // A contact whose push points this much upward counts as ground
    // (0.6 = surfaces up to about 53 degrees from flat).
    float groundNormalY = 0.6f;
};

class PhysicsWorld {
public:
    PhysicsSettings settings;

    // Advances every RigidBody by dt seconds and returns this step's contacts.
    // Rigid bodies should be top-level entities (or children of unrotated,
    // unscaled parents); their velocity is in world space.
    std::vector<Contact> step(Scene& scene, float dt);
};

// Moves an entity by a world-space offset, whatever its parent is.
void moveInWorld(Scene& scene, Entity e, const Vec3& offset);

} // namespace Engine
