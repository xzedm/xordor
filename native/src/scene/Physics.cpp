#include "scene/Physics.h"

#include "scene/Collision.h"

#include <algorithm>
#include <set>
#include <utility>

namespace Engine {
namespace {

struct Body {
    Entity entity;
    WorldCollider shape;
    bool dynamic = false; // has a non-kinematic RigidBody: collisions move it
    bool trigger = false;
};

std::vector<Body> gatherBodies(const Scene& scene) {
    std::vector<Body> bodies;
    scene.registry().each<Collider>([&](Entity e, const Collider& c) {
        const RigidBody* rb = scene.tryGet<RigidBody>(e);
        bodies.push_back({e, toWorld(c, scene.worldMatrix(e)), rb && !rb->kinematic, c.isTrigger});
    });
    return bodies;
}

void pushOut(Scene& scene, Entity e, const Vec3& normal, float distance, float groundNormalY) {
    moveInWorld(scene, e, normal * distance);
    if (RigidBody* rb = scene.tryGet<RigidBody>(e)) {
        // Cancel only the velocity going *into* the surface. What's left slides
        // along it: walk into a wall at an angle and you slide, not stop dead.
        const float into = glm::dot(rb->velocity, normal);
        if (into < 0.0f) rb->velocity -= normal * into;
        if (normal.y >= groundNormalY) rb->onGround = true;
    }
}

} // namespace

void moveInWorld(Scene& scene, Entity e, const Vec3& offset) {
    Transform& t = scene.get<Transform>(e);
    const Entity parent = scene.parentOf(e);
    if (parent.isNull()) {
        t.position += offset;
        return;
    }
    // A world-space offset, seen from inside the parent (undo its rotation and scale).
    t.position += glm::inverse(Mat3(scene.worldMatrix(parent))) * offset;
}

std::vector<Contact> PhysicsWorld::step(Scene& scene, float dt) {
    // 1. Integrate: the simplest scheme ("semi-implicit Euler": velocity first,
    //    then position with the new velocity), which is stable enough for games.
    scene.registry().each<RigidBody>([&](Entity e, RigidBody& rb) {
        rb.onGround = false;
        if (rb.kinematic) return;
        rb.velocity += settings.gravity * rb.gravityScale * dt;
        const float speed = glm::length(rb.velocity);
        if (speed > settings.maxSpeed) rb.velocity *= settings.maxSpeed / speed;
        moveInWorld(scene, e, rb.velocity * dt);
    });

    // 2. Resolve overlaps, a few times over. 3. Remember every touching pair once.
    std::vector<Contact> contacts;
    std::set<std::pair<SceneId, SceneId>> seen;
    const auto record = [&](const Body& a, const Body& b, bool trigger, const Vec3& normal) {
        const SceneId ia = scene.idOf(a.entity), ib = scene.idOf(b.entity);
        if (seen.insert({std::min(ia, ib), std::max(ia, ib)}).second) {
            contacts.push_back({a.entity, b.entity, trigger, normal});
        }
    };
    for (int iteration = 0; iteration < settings.iterations; ++iteration) {
        // Shapes are re-measured each pass: the last pass moved things.
        // TODO(performance): O(n^2) pairs per pass; a broad phase (grid or
        // sort-and-sweep) is the fix once scenes have hundreds of bodies.
        const std::vector<Body> bodies = gatherBodies(scene);
        bool movedAnything = false;
        for (size_t i = 0; i < bodies.size(); ++i) {
            for (size_t j = i + 1; j < bodies.size(); ++j) {
                const Body& a = bodies[i];
                const Body& b = bodies[j];
                if (a.trigger || b.trigger) {
                    if (iteration == 0 && overlaps(a.shape, b.shape)) record(a, b, true, Vec3(0.0f));
                    continue;
                }
                if (!a.dynamic && !b.dynamic) continue; // two static things: nothing can move
                const auto p = penetration(a.shape, b.shape);
                if (!p) continue;
                if (a.dynamic && b.dynamic) {
                    pushOut(scene, a.entity, p->normal, p->depth * 0.5f, settings.groundNormalY);
                    pushOut(scene, b.entity, -p->normal, p->depth * 0.5f, settings.groundNormalY);
                } else if (a.dynamic) {
                    pushOut(scene, a.entity, p->normal, p->depth, settings.groundNormalY);
                } else {
                    pushOut(scene, b.entity, -p->normal, p->depth, settings.groundNormalY);
                }
                record(a, b, false, p->normal);
                movedAnything = true;
            }
        }
        if (!movedAnything) break; // settled early
    }
    return contacts;
}

} // namespace Engine
