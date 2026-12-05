// Tests for the physics step, the event bus, contact tracking (enter / exit)
// and the input buffer that feeds gameplay. No GPU needed.

#include "core/InputBuffer.h"
#include "scene/Events.h"
#include "scene/Physics.h"

#include <doctest/doctest.h>

using namespace Engine;

namespace {

constexpr float Dt = 1.0f / 60.0f;

Entity addFloor(Scene& scene) {
    const Entity floor = scene.createEntity("Floor");
    scene.get<Transform>(floor).position = Vec3(0.0f, -0.5f, 0.0f); // top surface at y = 0
    scene.add<Collider>(floor).halfExtents = Vec3(10.0f, 0.5f, 10.0f);
    return floor;
}

Entity addBox(Scene& scene, const std::string& name, const Vec3& position, bool dynamic) {
    const Entity e = scene.createEntity(name);
    scene.get<Transform>(e).position = position;
    scene.add<Collider>(e);
    if (dynamic) scene.add<RigidBody>(e);
    return e;
}

void run(PhysicsWorld& world, Scene& scene, float seconds) {
    for (float t = 0.0f; t < seconds; t += Dt) world.step(scene, Dt);
}

} // namespace

TEST_SUITE("physics") {
    TEST_CASE("a body falls under gravity and comes to rest on the floor") {
        Scene scene;
        PhysicsWorld world;
        addFloor(scene);
        const Entity box = addBox(scene, "Box", Vec3(0.0f, 3.0f, 0.0f), true);

        world.step(scene, Dt);
        CHECK(scene.get<RigidBody>(box).velocity.y < 0.0f); // falling
        CHECK_FALSE(scene.get<RigidBody>(box).onGround);

        run(world, scene, 2.0f);
        // Resting with its bottom face on y = 0 (a 1 m box's center at 0.5).
        CHECK(scene.get<Transform>(box).position.y == doctest::Approx(0.5f).epsilon(0.01));
        CHECK(scene.get<RigidBody>(box).onGround);
        CHECK(std::fabs(scene.get<RigidBody>(box).velocity.y) < 0.5f); // not still accelerating
    }

    TEST_CASE("a wall stops a body, and it slides along instead of sticking") {
        Scene scene;
        PhysicsWorld world;
        world.settings.gravity = Vec3(0.0f);
        const Entity wall = addBox(scene, "Wall", Vec3(2.0f, 0.0f, 0.0f), false);
        scene.get<Collider>(wall).halfExtents = Vec3(0.5f, 5.0f, 5.0f);
        const Entity box = addBox(scene, "Box", Vec3(0.0f), true);
        scene.get<RigidBody>(box).velocity = Vec3(4.0f, 0.0f, 3.0f); // into the wall at an angle

        run(world, scene, 1.0f);
        const Vec3 p = scene.get<Transform>(box).position;
        CHECK(p.x <= 1.0f + 1e-3f);                          // stopped at the wall's face (1.5 - 0.5)
        CHECK(p.z > 2.5f);                                   // kept sliding along it
        CHECK(scene.get<RigidBody>(box).velocity.x <= 1e-3f); // the "into the wall" part is gone
        CHECK(scene.get<RigidBody>(box).velocity.z == doctest::Approx(3.0f));
        CHECK(scene.get<Transform>(wall).position.x == 2.0f); // static: never moves
    }

    TEST_CASE("two dynamic bodies push each other apart equally") {
        Scene scene;
        PhysicsWorld world;
        world.settings.gravity = Vec3(0.0f);
        const Entity a = addBox(scene, "A", Vec3(-0.3f, 0.0f, 0.0f), true);
        const Entity b = addBox(scene, "B", Vec3(0.3f, 0.0f, 0.0f), true);
        world.step(scene, Dt);
        CHECK(scene.get<Transform>(a).position.x == doctest::Approx(-0.5f));
        CHECK(scene.get<Transform>(b).position.x == doctest::Approx(0.5f));
    }

    TEST_CASE("kinematic bodies ignore gravity and push others; triggers push nothing") {
        Scene scene;
        PhysicsWorld world;
        const Entity platform = addBox(scene, "Platform", Vec3(0.0f), true);
        scene.get<RigidBody>(platform).kinematic = true;
        scene.get<RigidBody>(platform).velocity = Vec3(0.0f, 1.0f, 0.0f); // lifts at 1 m/s... but only scripts move kinematics
        const Entity rider = addBox(scene, "Rider", Vec3(0.0f, 0.95f, 0.0f), true);
        world.step(scene, Dt);
        CHECK(scene.get<Transform>(platform).position.y == 0.0f); // not moved by physics
        CHECK(scene.get<Transform>(rider).position.y >= 1.0f - 1e-4f); // pushed out on top
        CHECK(scene.get<RigidBody>(rider).onGround);

        const Entity zone = addBox(scene, "Zone", Vec3(5.0f, 0.0f, 0.0f), false);
        scene.get<Collider>(zone).isTrigger = true;
        const Entity ball = addBox(scene, "Ball", Vec3(5.2f, 0.0f, 0.0f), true);
        scene.get<RigidBody>(ball).gravityScale = 0.0f;
        const auto contacts = world.step(scene, Dt);
        CHECK(scene.get<Transform>(ball).position.x == doctest::Approx(5.2f)); // went right through
        bool sawTrigger = false;
        for (const Contact& c : contacts) sawTrigger |= c.trigger && (c.a == ball || c.b == ball);
        CHECK(sawTrigger);
    }

    TEST_CASE("a child rigid body moves in world space even under a moved parent") {
        Scene scene;
        const Entity parent = scene.createEntity("Parent");
        scene.get<Transform>(parent).position = Vec3(10.0f, 0.0f, 0.0f);
        scene.get<Transform>(parent).scale = Vec3(2.0f);
        const Entity child = scene.createEntity("Child");
        scene.setParent(child, parent, false);
        moveInWorld(scene, child, Vec3(0.0f, 4.0f, 0.0f));
        CHECK(Math::nearlyEqual(scene.worldPosition(child), Vec3(10.0f, 4.0f, 0.0f)));
    }

    TEST_CASE("event bus: typed delivery, in order, queued until dispatch") {
        EventBus bus;
        std::vector<std::string> log;
        bus.subscribe<NamedEvent>([&](const NamedEvent& e) { log.push_back(e.name); });
        bus.subscribe<CollisionBegan>([&](const CollisionBegan& e) { log.push_back("began " + std::to_string(e.a)); });
        bus.publish(NamedEvent{"first", {}});
        bus.publish(CollisionBegan{7, 8, false, Vec3(0.0f)});
        CHECK(log.empty()); // nothing until dispatch
        bus.dispatch();
        CHECK(log == std::vector<std::string>{"first", "began 7"});
    }

    TEST_CASE("event bus: handlers may publish; a runaway loop is stopped") {
        EventBus bus;
        int count = 0;
        bus.subscribe<NamedEvent>([&](const NamedEvent& e) {
            ++count;
            if (e.name == "ping") bus.publish(NamedEvent{"pong", {}});   // one follow-up: delivered in the same dispatch
            if (e.name == "forever") bus.publish(NamedEvent{"forever", {}});
        });
        bus.publish(NamedEvent{"ping", {}});
        bus.dispatch();
        CHECK(count == 2);
        bus.publish(NamedEvent{"forever", {}});
        bus.dispatch();
        CHECK(count == 2 + EventBus::MaxRounds);
        CHECK(bus.pending() == 1); // held over, not lost
        bus.clear();
    }

    TEST_CASE("event bus: unsubscribe") {
        EventBus bus;
        int count = 0;
        const auto id = bus.subscribe<NamedEvent>([&](const NamedEvent&) { ++count; });
        bus.unsubscribe(id);
        bus.publish(NamedEvent{"x", {}});
        bus.dispatch();
        CHECK(count == 0);
    }

    TEST_CASE("contact tracker: began once, ended once") {
        Scene scene;
        PhysicsWorld world;
        EventBus bus;
        ContactTracker tracker;
        int began = 0, ended = 0;
        bus.subscribe<CollisionBegan>([&](const CollisionBegan&) { ++began; });
        bus.subscribe<CollisionEnded>([&](const CollisionEnded&) { ++ended; });
        addFloor(scene);
        const Entity box = addBox(scene, "Box", Vec3(0.0f, 0.6f, 0.0f), true);

        for (int i = 0; i < 30; ++i) { // lands, then rests: one "began" only
            tracker.update(scene, world.step(scene, Dt), bus);
            bus.dispatch();
        }
        CHECK(began == 1);
        CHECK(ended == 0);
        scene.get<Transform>(box).position.y = 5.0f; // lifted away
        scene.get<RigidBody>(box).velocity = Vec3(0.0f);
        tracker.update(scene, world.step(scene, Dt), bus);
        bus.dispatch();
        CHECK(ended == 1);
    }

    TEST_CASE("input buffer: a tap between fixed steps is seen by exactly one step") {
        Input input;
        InputBuffer buffer;
        // Frame 1: Space tapped (pressed and released within the frame); no fixed step runs.
        input.onKey(Key::Space, true);
        input.onKey(Key::Space, false);
        buffer.captureFrame(input);
        input.endFrame();
        // Frame 2: nothing new; two fixed steps run.
        buffer.captureFrame(input);
        CHECK(buffer.pressed(Key::Space)); // step 1 sees it...
        CHECK_FALSE(buffer.down(Key::Space));
        buffer.consumeStep();
        CHECK_FALSE(buffer.pressed(Key::Space)); // ...step 2 doesn't: no double jump
        input.endFrame();

        input.onMouseMove(Vec2(10.0f, 10.0f));
        input.onMouseMove(Vec2(15.0f, 10.0f));
        buffer.captureFrame(input);
        CHECK(buffer.mouseDelta().x == doctest::Approx(5.0f));
    }

    TEST_CASE("key names for scripts") {
        CHECK(keyFromName("W") == Key::W);
        CHECK(keyFromName("w") == Key::W);
        CHECK(keyFromName("Space") == Key::Space);
        CHECK(keyFromName("LeftShift") == Key::LeftShift);
        CHECK(keyFromName("7") == Key::Num7);
        CHECK(keyFromName("Nope") == Key::Unknown);
    }
}
