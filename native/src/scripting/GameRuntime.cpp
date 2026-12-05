#include "scripting/GameRuntime.h"

namespace Engine {

GameRuntime::GameRuntime(Scene& scene, const AssetRegistry& registry, const SceneSerializer& serializer)
    : scene_(scene), scripts_(scene, registry, serializer, events_, input_) {}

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
