#include "scripting/GameRuntime.h"

namespace Engine {

ScriptPointer makePointer(const Vec2& mouse, const Vec2& viewPosition, const Vec2& viewSize, const CameraView& camera,
                          float hudWidth) {
    ScriptPointer pointer;
    if (viewSize.x <= 0.0f || viewSize.y <= 0.0f) return pointer;
    const Vec2 local = (mouse - viewPosition) / viewSize; // 0..1 across the view
    if (local.x < 0.0f || local.y < 0.0f || local.x > 1.0f || local.y > 1.0f) return pointer;
    pointer.valid = true;
    pointer.hud = Vec2(local.x * hudWidth, local.y * HudCanvas::Height);
    // Screen to world: the same un-projection the editor uses for clicking.
    pointer.ray = rayFromScreen(Vec2(local.x * 2.0f - 1.0f, 1.0f - local.y * 2.0f), glm::inverse(camera.viewProjection()));
    return pointer;
}

GameRuntime::GameRuntime(Scene& scene, const AssetRegistry& registry, const SceneSerializer& serializer)
    : scene_(scene), scripts_(scene, registry, serializer, events_, input_, hud_, pointer_) {}

void GameRuntime::frame(const Input& input, double frameSeconds, bool acceptInput) {
    if (acceptInput) {
        input_.captureFrame(input);
    } else {
        input_.reset();
    }
    scripts_.reloadIfChanged(frameSeconds);
}

void GameRuntime::fixedStep(float dt) {
    scene_.beginFixedStep();
    scripts_.update(dt);
    const std::vector<Contact> contacts = physics_.step(scene_, dt);
    contacts_.update(scene_, contacts, events_);
    events_.dispatch();
    scripts_.flushDestroyed();
    input_.consumeStep();
}

} // namespace Engine
