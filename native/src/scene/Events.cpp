#include "scene/Events.h"

#include "core/Log.h"

#include <algorithm>
#include <tuple>

namespace Engine {

void EventBus::unsubscribe(SubscriptionId id) {
    for (auto& [type, list] : handlers_) {
        list.erase(std::remove_if(list.begin(), list.end(), [id](const Handler& h) { return h.id == id; }), list.end());
    }
}

void EventBus::dispatch() {
    for (int round = 0; round < MaxRounds && !queue_.empty(); ++round) {
        // Take the queue: handlers may publish more, which go into a fresh one.
        std::vector<Queued> batch = std::move(queue_);
        queue_.clear();
        for (const Queued& queued : batch) {
            const auto it = handlers_.find(queued.type);
            if (it == handlers_.end()) continue;
            // Copy: a handler may subscribe or unsubscribe while we're calling.
            const std::vector<Handler> handlers = it->second;
            for (const Handler& h : handlers) h.call(queued.event());
        }
    }
    if (!queue_.empty()) {
        ENGINE_WARN("Events: still ", queue_.size(), " left after ", MaxRounds,
                    " rounds (do handlers publish the event they handle?); they wait for the next step");
    }
}

void ContactTracker::update(const Scene& scene, const std::vector<Contact>& contacts, EventBus& bus) {
    std::set<Key> current;
    for (const Contact& c : contacts) {
        // Order each pair the same way every step (smaller id first), so
        // (crate, ball) this step matches (ball, crate) last step.
        SceneId a = scene.idOf(c.a), b = scene.idOf(c.b);
        Vec3 normal = c.normal;
        if (a > b) {
            std::swap(a, b);
            normal = -normal;
        }
        const Key key{a, b, c.trigger};
        current.insert(key);
        if (!previous_.count(key)) bus.publish(CollisionBegan{a, b, c.trigger, normal});
    }
    for (const Key& key : previous_) {
        if (!current.count(key)) bus.publish(CollisionEnded{key.a, key.b, key.trigger});
    }
    previous_ = std::move(current);
}

} // namespace Engine
