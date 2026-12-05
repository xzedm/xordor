#pragma once
// Events: one part of the game announces something; any number of other
// parts react, without knowing about each other.
//
//   bus.subscribe<CollisionBegan>([](const CollisionBegan& e) { ... });
//   bus.publish(CollisionBegan{a, b, false});   // queued
//   bus.dispatch();                              // delivered, in order
//
// Why queue instead of calling handlers right away? Events often come from the
// middle of a loop (the physics step, a script's update). A handler that
// destroys an entity right there would pull data out from under that loop.
// Queued events are delivered at one safe point per step, after the loops.
//
// The bus is typed: each event is a plain struct, and subscribers name the
// struct they want. Scripts get the same bus by name (NamedEvent).

#include "scene/Physics.h"
#include "scene/Scene.h"

#include <nlohmann/json.hpp>

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Engine {

// ---------------------------------------------------------------- built-in events
// Two entities started / stopped touching. Ids rather than handles: an
// "ended" event can arrive after one of them was destroyed.
struct CollisionBegan {
    SceneId a = 0;
    SceneId b = 0;
    bool trigger = false;
    Vec3 normal{0.0f}; // the way a was pushed away from b (zero for triggers)
};
struct CollisionEnded {
    SceneId a = 0;
    SceneId b = 0;
    bool trigger = false;
};
// An event made up by a game, by name, with any data: "coinCollected",
// {"value": 5}. Scripts publish and subscribe to these; so can C++.
struct NamedEvent {
    std::string name;
    nlohmann::ordered_json data;
};

class EventBus {
public:
    using SubscriptionId = int;

    template <typename E>
    SubscriptionId subscribe(std::function<void(const E&)> handler) {
        const SubscriptionId id = nextId_++;
        handlers_[std::type_index(typeid(E))].push_back(
            {id, [handler = std::move(handler)](const void* event) { handler(*static_cast<const E*>(event)); }});
        return id;
    }
    void unsubscribe(SubscriptionId id);

    // Queued until dispatch().
    template <typename E>
    void publish(E event) {
        auto shared = std::make_shared<E>(std::move(event));
        queue_.push_back({std::type_index(typeid(E)), [shared] { return static_cast<const void*>(shared.get()); }});
    }

    // Delivers everything queued, oldest first. Events published by handlers
    // during this call are delivered too, up to a limit that stops a handler
    // that keeps publishing from looping forever.
    void dispatch();
    std::size_t pending() const { return queue_.size(); }
    void clear() { queue_.clear(); }

    static constexpr int MaxRounds = 16;

private:
    struct Handler {
        SubscriptionId id;
        std::function<void(const void*)> call;
    };
    struct Queued {
        std::type_index type;
        std::function<const void*()> event; // keeps the event alive until delivered
    };
    std::unordered_map<std::type_index, std::vector<Handler>> handlers_;
    std::vector<Queued> queue_;
    SubscriptionId nextId_ = 1;
};

// Turns the physics step's list of "who touches whom right now" into
// "who *started* and who *stopped* touching", by comparing with the previous
// step. Games almost always care about the change, not the state: play the
// sound once when the player lands, not every frame they stand there.
class ContactTracker {
public:
    // Publishes CollisionBegan / CollisionEnded on the bus.
    void update(const Scene& scene, const std::vector<Contact>& contacts, EventBus& bus);
    void clear() { previous_.clear(); }

private:
    struct Key {
        SceneId a, b;
        bool trigger;
        bool operator<(const Key& o) const { return std::tie(a, b, trigger) < std::tie(o.a, o.b, o.trigger); }
    };
    std::set<Key> previous_;
};

} // namespace Engine
