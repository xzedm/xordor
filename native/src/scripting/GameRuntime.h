#pragma once
// GameRuntime: everything that makes a scene *run*, in one place, so the game
// program and the editor's Play mode run a scene exactly the same way.
//
// Each frame:   frame(input, seconds)    buffer input; reload edited scripts
// Each fixed step (the Application decides how many per frame):
//
//   fixedStep(dt)
//     1. scene.beginFixedStep()    remember transforms, for smooth rendering
//     2. scripts.update(dt)        onStart / onUpdate: gameplay decides
//     3. physics.step(dt)          things move, land, collide
//     4. contacts -> events        who started / stopped touching
//     5. events.dispatch()         onCollisionEnter, onTriggerEnter, named events
//     6. scripts.flushDestroyed()  entities scripts destroyed go away now
//     7. input.consumeStep()       this step's key presses are used up
//
// Scripts run before physics, so a script that sets a velocity sees the
// result after this same step's collisions, and collision callbacks run with
// positions already resolved.

#include "assets/AssetRegistry.h"
#include "assets/SceneSerializer.h"
#include "core/Input.h"
#include "core/InputBuffer.h"
#include "render/Camera.h"
#include "scene/Events.h"
#include "scene/Physics.h"
#include "scripting/ScriptHost.h"

namespace Engine {

// The pointer for scripts, from a mouse position inside a view: `mouse` and
// `viewPosition` / `viewSize` in the same units (window pixels, say), the
// camera the view shows, and the HUD canvas width for that view's shape.
ScriptPointer makePointer(const Vec2& mouse, const Vec2& viewPosition, const Vec2& viewSize, const CameraView& camera,
                          float hudWidth);

class GameRuntime {
public:
    // The scene, registry and serializer must outlive the runtime.
    GameRuntime(Scene& scene, const AssetRegistry& registry, const SceneSerializer& serializer);

    // Once per frame, before the fixed steps. acceptInput = false (the editor
    // viewport isn't focused, say) gives scripts no keys this frame.
    void frame(const Input& input, double frameSeconds, bool acceptInput = true);
    void fixedStep(float dt);

    PhysicsWorld& physics() { return physics_; }
    EventBus& events() { return events_; }
    ScriptHost& scripts() { return scripts_; }
    InputBuffer& input() { return input_; }
    HudCanvas& hud() { return hud_; }
    // Each frame, from the host program: where the mouse points (for aiming).
    void setPointer(const ScriptPointer& pointer) { pointer_ = pointer; }
    bool takeRestartRequest() { return scripts_.takeRestartRequest(); }
    const std::string& status() const { return scripts_.status(); }

private:
    Scene& scene_;
    PhysicsWorld physics_;
    EventBus events_;
    ContactTracker contacts_;
    InputBuffer input_;
    HudCanvas hud_;
    ScriptPointer pointer_;
    ScriptHost scripts_; // last: it refers to the members above
};

} // namespace Engine
