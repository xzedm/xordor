#include "scripting/ScriptHost.h"

#include "core/Log.h"
#include "core/Paths.h"
#include "scene/Physics.h"

// The only file that includes sol2 (see the note at the end of ScriptHost.h).
// Binding rule for this file: expose fields with sol::property(getter, setter),
// never as member pointers (&Vec3::x). Clang 18 rejects sol2's member-pointer
// path, and properties are clearer anyway.
#include <sol/sol.hpp>

#include <cmath>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace Engine {
namespace {

// A script gets this many Lua instructions per call before it's stopped: far
// more than any real update needs, few enough to catch `while true do end`.
constexpr long long InstructionBudget = 50'000'000;
constexpr int HookEvery = 10'000; // check the budget every N instructions

} // namespace

// A handle to an entity, as scripts see it: "self.entity", "other", or what
// scene.find returns. It stores the SceneId, not a pointer, so a script holding
// one after the entity is destroyed gets a clear error instead of a crash.
struct EntityRef {
    ScriptHost::Impl* host = nullptr;
    SceneId id = 0;
};

struct ScriptHost::Impl {
    Scene& scene;
    const AssetRegistry& registry;
    const SceneSerializer& serializer;
    EventBus& events;
    const InputBuffer& input;
    HudCanvas& hud;
    const ScriptPointer& pointer;
    bool restartRequested = false;

    sol::state lua;

    struct LoadedScript {
        sol::table cls; // the table the file returned
        std::filesystem::file_time_type fileTime{};
        bool ok = false;
    };
    std::unordered_map<AssetId, LoadedScript> scripts;

    struct Instance {
        AssetId script;
        sol::table self;
        sol::table metatable; // __index = the class; swapped on reload
        bool started = false;
        bool broken = false; // an error happened: skip until the file changes
    };
    std::unordered_map<SceneId, Instance> instances;

    std::vector<SceneId> pendingDestroy;
    std::vector<EventBus::SubscriptionId> subscriptions;
    std::vector<std::pair<std::string, sol::protected_function>> namedHandlers;

    std::string status;
    double time = 0.0;
    int errors = 0;
    double watchTimer = 0.0;
    long long budget = InstructionBudget;

    Impl(Scene& s, const AssetRegistry& r, const SceneSerializer& ser, EventBus& e, const InputBuffer& in, HudCanvas& h,
         const ScriptPointer& p)
        : scene(s), registry(r), serializer(ser), events(e), input(in), hud(h), pointer(p) {}

    // ------------------------------------------------------------ helpers
    Entity resolve(const EntityRef& ref) const {
        const Entity e = scene.findById(ref.id);
        if (e.isNull()) {
            // A C++ exception: sol2 turns it into a Lua error with this text.
            throw std::runtime_error("entity " + std::to_string(ref.id) + " no longer exists");
        }
        return e;
    }
    EntityRef ref(Entity e) { return EntityRef{this, scene.idOf(e)}; }
    std::string label(const Instance& inst, SceneId id) const {
        const AssetRecord* record = registry.find(inst.script);
        return (record ? record->path : std::string("script")) + " on \"" + scene.nameOf(scene.findById(id)) + "\"";
    }

    // Lua values <-> JSON (properties, spawn descriptions, event data).
    Json toJson(const sol::object& value) const;
    sol::object toLua(const Json& value);
    void resolveAssetPaths(Json& value) const;

    void bind();
    std::optional<sol::table> loadScript(AssetId id, std::string* error);
    Instance* instanceFor(Entity e, const Script& script);

    template <typename... Args>
    void call(SceneId id, Instance& inst, const char* function, Args&&... args) {
        if (inst.broken) return;
        sol::object f = inst.self[function];
        if (f.get_type() != sol::type::function) return; // callbacks are optional
        sol::protected_function pf = f;
        budget = InstructionBudget;
        const sol::protected_function_result result = pf(inst.self, std::forward<Args>(args)...);
        if (!result.valid()) {
            const sol::error error = result;
            ENGINE_ERROR("Script error in ", label(inst, id), " (", function, "): ", error.what(),
                         "\n  This entity's script is paused until the file is fixed and saved.");
            inst.broken = true;
            ++errors;
        }
    }

    void onContact(SceneId self, SceneId other, bool began, bool trigger, const Vec3& normal) {
        const Entity otherEntity = scene.findById(other);
        // No callbacks about an entity that's already gone (a collected coin
        // "ending" its contact with the player): the script couldn't use it.
        if (otherEntity.isNull()) return;
        auto it = instances.find(self);
        if (it == instances.end()) {
            // An entity spawned during this step has no script instance yet
            // (they're normally made at the start of the next step). If it
            // touched something right away, like a bullet fired point-blank,
            // that "began" would be lost for good. So start its script now.
            const Entity e = scene.findById(self);
            const Script* script = e.isNull() ? nullptr : scene.tryGet<Script>(e);
            if (!script) return;
            Instance* inst = instanceFor(e, *script);
            if (!inst->started && !inst->broken) {
                inst->started = true;
                call(self, *inst, "onStart");
            }
            it = instances.find(self);
            if (it == instances.end()) return;
        }
        const EntityRef otherRef{this, other};
        if (trigger) {
            call(self, it->second, began ? "onTriggerEnter" : "onTriggerExit", otherRef);
        } else if (began) {
            call(self, it->second, "onCollisionEnter", otherRef, normal);
        } else {
            call(self, it->second, "onCollisionExit", otherRef);
        }
    }
};

// ---------------------------------------------------------------- Lua <-> JSON

Json ScriptHost::Impl::toJson(const sol::object& value) const {
    switch (value.get_type()) {
    case sol::type::lua_nil: return nullptr;
    case sol::type::boolean: return value.as<bool>();
    case sol::type::number: {
        const double d = value.as<double>();
        return d == std::floor(d) && std::fabs(d) < 1e15 ? Json(static_cast<long long>(d)) : Json(d);
    }
    case sol::type::string: return value.as<std::string>();
    case sol::type::userdata:
        if (value.is<Vec3>()) return jsonArray(value.as<Vec3>());
        if (value.is<EntityRef>()) return value.as<EntityRef>().id;
        throw std::runtime_error("can't store this kind of value as data");
    case sol::type::table: {
        // A table with keys 1..n is a list; anything else is an object.
        const sol::table table = value;
        const std::size_t n = table.size();
        std::size_t keys = 0;
        for (const auto& kv : table) { (void)kv; ++keys; }
        if (n > 0 && n == keys) {
            Json array = Json::array();
            for (std::size_t i = 1; i <= n; ++i) array.push_back(toJson(table[i]));
            return array;
        }
        Json object = Json::object();
        for (const auto& [k, v] : table) object[k.as<std::string>()] = toJson(v);
        return object;
    }
    default: throw std::runtime_error("can't store a function or thread as data");
    }
}

sol::object ScriptHost::Impl::toLua(const Json& value) {
    if (value.is_null()) return sol::lua_nil;
    if (value.is_boolean()) return sol::make_object(lua, value.get<bool>());
    // Lua 5.4 tells integers from floats (10 prints as "10", 10.0 as "10.0"),
    // so keep whole numbers whole.
    if (value.is_number_integer()) return sol::make_object(lua, value.get<long long>());
    if (value.is_number()) return sol::make_object(lua, value.get<double>());
    if (value.is_string()) return sol::make_object(lua, value.get<std::string>());
    if (value.is_array()) {
        // [x, y, z] of numbers becomes a Vec3: properties like "axis" and
        // "offset" are nearly always vectors.
        if (value.size() == 3 && value[0].is_number() && value[1].is_number() && value[2].is_number()) {
            return sol::make_object(lua, Vec3(value[0].get<float>(), value[1].get<float>(), value[2].get<float>()));
        }
        sol::table t = lua.create_table();
        for (std::size_t i = 0; i < value.size(); ++i) t[i + 1] = toLua(value[i]);
        return t;
    }
    sol::table t = lua.create_table();
    for (const auto& item : value.items()) t[item.key()] = toLua(item.value());
    return t;
}

void ScriptHost::Impl::resolveAssetPaths(Json& value) const {
    // Scripts name assets by path ("models/barrel.obj", "builtin:cube"); scene
    // data stores ids. Swap any string that is a known asset path for its id.
    if (value.is_string()) {
        const std::string s = value.get<std::string>();
        if (s == "builtin:cube") value = BuiltinAssets::Cube.toString();
        else if (s == "builtin:plane") value = BuiltinAssets::Plane.toString();
        else if (s == "builtin:sphere") value = BuiltinAssets::Sphere.toString();
        else if (const AssetRecord* record = registry.findByPath(s)) value = record->id.toString();
    } else if (value.is_structured()) {
        for (auto& item : value) resolveAssetPaths(item);
    }
}

// ---------------------------------------------------------------- the API

void ScriptHost::Impl::bind() {
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string, sol::lib::table);

    // The endless-loop guard: Lua calls this every HookEvery instructions.
    *static_cast<Impl**>(lua_getextraspace(lua.lua_state())) = this;
    lua_sethook(
        lua.lua_state(),
        [](lua_State* L, lua_Debug*) {
            Impl* self = *static_cast<Impl**>(lua_getextraspace(L));
            self->budget -= HookEvery;
            if (self->budget < 0) luaL_error(L, "script ran too long (an endless loop?)");
        },
        LUA_MASKCOUNT, HookEvery);

    // ---- Vec3
    lua.new_usertype<Vec3>(
        "Vec3", sol::constructors<Vec3(), Vec3(float, float, float)>(),
        "x", sol::property([](const Vec3& v) { return v.x; }, [](Vec3& v, float f) { v.x = f; }),
        "y", sol::property([](const Vec3& v) { return v.y; }, [](Vec3& v, float f) { v.y = f; }),
        "z", sol::property([](const Vec3& v) { return v.z; }, [](Vec3& v, float f) { v.z = f; }),
        sol::meta_function::addition, [](const Vec3& a, const Vec3& b) { return a + b; },
        sol::meta_function::subtraction, [](const Vec3& a, const Vec3& b) { return a - b; },
        sol::meta_function::multiplication,
        sol::overload([](const Vec3& a, float s) { return a * s; }, [](float s, const Vec3& a) { return a * s; },
                      [](const Vec3& a, const Vec3& b) { return a * b; }),
        sol::meta_function::division, [](const Vec3& a, float s) { return a / s; },
        sol::meta_function::unary_minus, [](const Vec3& a) { return -a; },
        sol::meta_function::equal_to, [](const Vec3& a, const Vec3& b) { return a == b; },
        sol::meta_function::to_string,
        [](const Vec3& v) {
            std::ostringstream s;
            s << "Vec3(" << v.x << ", " << v.y << ", " << v.z << ")";
            return s.str();
        },
        "length", [](const Vec3& v) { return glm::length(v); },
        "normalized", [](const Vec3& v) { const float l = glm::length(v); return l > 1e-8f ? v / l : Vec3(0.0f); },
        "dot", [](const Vec3& a, const Vec3& b) { return glm::dot(a, b); },
        "cross", [](const Vec3& a, const Vec3& b) { return glm::cross(a, b); },
        "lerp", [](const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; },
        "distance", [](const Vec3& a, const Vec3& b) { return glm::length(a - b); });

    // ---- Entity
    lua.new_usertype<EntityRef>(
        "Entity", sol::no_constructor,
        "valid", [](const EntityRef& r) { return r.host->scene.isAlive(r.host->scene.findById(r.id)); },
        "id", [](const EntityRef& r) { return r.id; },
        "name", [](const EntityRef& r) { return r.host->scene.nameOf(r.host->resolve(r)); },
        "position", sol::property(
            [](const EntityRef& r) { return r.host->scene.get<Transform>(r.host->resolve(r)).position; },
            [](const EntityRef& r, const Vec3& p) { r.host->scene.get<Transform>(r.host->resolve(r)).position = p; }),
        "rotation", sol::property(
            [](const EntityRef& r) { return Math::eulerDegreesFromQuat(r.host->scene.get<Transform>(r.host->resolve(r)).rotation); },
            [](const EntityRef& r, const Vec3& degrees) {
                r.host->scene.get<Transform>(r.host->resolve(r)).rotation = Math::quatFromEulerDegrees(degrees);
            }),
        "scale", sol::property(
            [](const EntityRef& r) { return r.host->scene.get<Transform>(r.host->resolve(r)).scale; },
            [](const EntityRef& r, const Vec3& s) { r.host->scene.get<Transform>(r.host->resolve(r)).scale = s; }),
        "worldPosition", [](const EntityRef& r) { return r.host->scene.worldPosition(r.host->resolve(r)); },
        "forward", [](const EntityRef& r) { return glm::normalize(-Vec3(r.host->scene.worldMatrix(r.host->resolve(r))[2])); },
        "right", [](const EntityRef& r) { return glm::normalize(Vec3(r.host->scene.worldMatrix(r.host->resolve(r))[0])); },
        "translate", [](const EntityRef& r, const Vec3& offset) { moveInWorld(r.host->scene, r.host->resolve(r), offset); },
        "rotate",
        [](const EntityRef& r, float pitch, float yaw, float roll) {
            // About the entity's own axes, like turning a handheld object.
            Transform& t = r.host->scene.get<Transform>(r.host->resolve(r));
            t.rotation = glm::normalize(t.rotation * Math::quatFromEulerDegrees(Vec3(pitch, yaw, roll)));
        },
        "rotateAround",
        [](const EntityRef& r, const Vec3& axis, float degrees) {
            // Around a world-space axis through the entity's own position.
            if (glm::length(axis) < 1e-8f) return;
            Transform& t = r.host->scene.get<Transform>(r.host->resolve(r));
            t.rotation = glm::normalize(glm::angleAxis(Math::toRadians(degrees), glm::normalize(axis)) * t.rotation);
        },
        "lookAt",
        [](const EntityRef& r, const Vec3& target) {
            Scene& s = r.host->scene;
            const Entity e = r.host->resolve(r);
            const Vec3 d = target - s.worldPosition(e);
            if (glm::length(d) < 1e-6f) return;
            const Vec3 dir = glm::normalize(d);
            // Same yaw / pitch as the camera (render/Camera.cpp), so -Z faces the target.
            const float yaw = std::atan2(-dir.x, -dir.z);
            const float pitch = std::asin(Math::clamp(dir.y, -1.0f, 1.0f));
            s.get<Transform>(e).rotation = glm::angleAxis(yaw, Math::WorldUp) * glm::angleAxis(pitch, Math::WorldRight);
        },
        "velocity", sol::property(
            [](const EntityRef& r) {
                const RigidBody* rb = r.host->scene.tryGet<RigidBody>(r.host->resolve(r));
                if (!rb) throw std::runtime_error("\"" + r.host->scene.nameOf(r.host->resolve(r)) + "\" has no rigidBody");
                return rb->velocity;
            },
            [](const EntityRef& r, const Vec3& v) {
                RigidBody* rb = r.host->scene.tryGet<RigidBody>(r.host->resolve(r));
                if (!rb) throw std::runtime_error("\"" + r.host->scene.nameOf(r.host->resolve(r)) + "\" has no rigidBody");
                rb->velocity = v;
            }),
        "onGround", [](const EntityRef& r) {
            const RigidBody* rb = r.host->scene.tryGet<RigidBody>(r.host->resolve(r));
            return rb && rb->onGround;
        },
        "color", sol::property(
            [](const EntityRef& r) {
                const MeshRenderer* mr = r.host->scene.tryGet<MeshRenderer>(r.host->resolve(r));
                return mr ? mr->material.baseColor : Vec3(1.0f);
            },
            [](const EntityRef& r, const Vec3& c) {
                if (MeshRenderer* mr = r.host->scene.tryGet<MeshRenderer>(r.host->resolve(r))) mr->material.baseColor = c;
            }),
        "visible", sol::property(
            [](const EntityRef& r) {
                const MeshRenderer* mr = r.host->scene.tryGet<MeshRenderer>(r.host->resolve(r));
                return mr && mr->visible;
            },
            [](const EntityRef& r, bool v) {
                if (MeshRenderer* mr = r.host->scene.tryGet<MeshRenderer>(r.host->resolve(r))) mr->visible = v;
            }),
        "parent", [](const EntityRef& r) -> sol::object {
            const Entity p = r.host->scene.parentOf(r.host->resolve(r));
            return p.isNull() ? sol::object(sol::lua_nil) : sol::make_object(r.host->lua, r.host->ref(p));
        },
        "child", [](const EntityRef& r, const std::string& name) -> sol::object {
            for (Entity c : r.host->scene.childrenOf(r.host->resolve(r))) {
                if (r.host->scene.nameOf(c) == name) return sol::make_object(r.host->lua, r.host->ref(c));
            }
            return sol::lua_nil;
        },
        // Destroyed at the end of the step, so code after this line in the
        // same update still works with the entity.
        "destroy", [](const EntityRef& r) { r.host->pendingDestroy.push_back(r.id); },
        // other:has("rigidBody"): does it have this component (by its scene-file key)?
        "has", [](const EntityRef& r, const std::string& key) {
            return r.host->serializer.hasComponent(r.host->scene, r.host->resolve(r), key);
        },
        // other:send("takeDamage", 10): call a function on the other entity's
        // script. Returns what it returns, or nil if there's no such script or
        // function, so callers don't need to know what the other entity is.
        "send", [](const EntityRef& r, const std::string& name, sol::variadic_args args) -> sol::object {
            Impl& h = *r.host;
            r.host->resolve(r);
            const auto it = h.instances.find(r.id);
            if (it == h.instances.end() || it->second.broken) return sol::lua_nil;
            Instance& inst = it->second;
            sol::object f = inst.self[name];
            if (f.get_type() != sol::type::function) return sol::lua_nil;
            sol::protected_function pf = f;
            const std::vector<sol::object> forwarded(args.begin(), args.end());
            const sol::protected_function_result result = pf(inst.self, sol::as_args(forwarded));
            if (!result.valid()) {
                const sol::error error = result;
                ENGINE_ERROR("Script error in ", h.label(inst, r.id), " (", name, ", called with send): ", error.what());
                inst.broken = true;
                ++h.errors;
                return sol::lua_nil;
            }
            return result.get<sol::object>();
        },
        sol::meta_function::equal_to, [](const EntityRef& a, const EntityRef& b) { return a.id == b.id; },
        sol::meta_function::to_string, [](const EntityRef& r) {
            const Entity e = r.host->scene.findById(r.id);
            return "Entity(" + (e.isNull() ? std::string("destroyed") : r.host->scene.nameOf(e)) + ")";
        });

    // ---- scene
    sol::table sceneApi = lua.create_named_table("scene");
    sceneApi["find"] = [this](const std::string& name) -> sol::object {
        const Entity e = scene.findByName(name);
        return e.isNull() ? sol::object(sol::lua_nil) : sol::make_object(lua, ref(e));
    };
    // scene.spawn{ name = "Bullet", transform = { position = Vec3.new(0, 1, 0) },
    //              meshRenderer = { mesh = "builtin:sphere" }, rigidBody = {}, ... }
    // The table holds the same components as an entity in a scene file.
    sceneApi["spawn"] = [this](const sol::table& description) {
        Json entity = toJson(description);
        if (!entity.is_object()) throw std::runtime_error("scene.spawn takes a table of components");
        resolveAssetPaths(entity);
        if (!entity.contains("name")) entity["name"] = "Spawned";
        entity["id"] = scene.reserveId();
        std::string error;
        const Entity e = serializer.loadEntityTree(scene, Json::array({entity}), true, NullEntity, &error);
        if (e.isNull()) throw std::runtime_error("scene.spawn: " + error);
        return ref(e);
    };

    // ---- input (read from the buffer: each press is seen by one step)
    sol::table inputApi = lua.create_named_table("input");
    const auto keyOf = [](const std::string& name) {
        const Key k = keyFromName(name);
        if (k == Key::Unknown) throw std::runtime_error("unknown key name \"" + name + "\" (try \"W\", \"Space\", \"LeftShift\")");
        return k;
    };
    inputApi["down"] = [this, keyOf](const std::string& name) { return input.down(keyOf(name)); };
    inputApi["pressed"] = [this, keyOf](const std::string& name) { return input.pressed(keyOf(name)); };
    inputApi["mouseDown"] = [this](int button) { return input.mouseDown(static_cast<MouseButton>(button)); };
    inputApi["mousePressed"] = [this](int button) { return input.mousePressed(static_cast<MouseButton>(button)); };
    inputApi["mouseDelta"] = [this]() { return std::make_tuple(input.mouseDelta().x, input.mouseDelta().y); };
    // Where the cursor is on the HUD canvas (720 tall, y down), or nil when
    // it's outside the game view.
    inputApi["mousePosition"] = [this]() -> std::tuple<sol::object, sol::object> {
        if (!pointer.valid) return {sol::lua_nil, sol::lua_nil};
        return {sol::make_object(lua, pointer.hud.x), sol::make_object(lua, pointer.hud.y)};
    };
    // The ray from the camera through the cursor: origin, direction. Aim by
    // intersecting it with the ground (see scripts/shooter/player.lua).
    inputApi["mouseRay"] = [this]() -> std::tuple<sol::object, sol::object> {
        if (!pointer.valid) return {sol::lua_nil, sol::lua_nil};
        return {sol::make_object(lua, pointer.ray.origin), sol::make_object(lua, pointer.ray.direction)};
    };

    // ---- hud (immediate mode: draw everything again each step)
    sol::table hudApi = lua.create_named_table("hud");
    hudApi["width"] = [this]() { return hud.width; };
    hudApi["height"] = []() { return HudCanvas::Height; };
    hudApi["rect"] = [this](float x, float y, float w, float h, float r, float g, float b, sol::optional<float> a) {
        hud.rect(Vec2(x, y), Vec2(w, h), Vec4(r, g, b, a.value_or(1.0f)));
    };
    hudApi["text"] = [this](float x, float y, const std::string& text, float size, sol::optional<float> r,
                            sol::optional<float> g, sol::optional<float> b, sol::optional<float> a) {
        hud.text(Vec2(x, y), text, size, Vec4(r.value_or(1.0f), g.value_or(1.0f), b.value_or(1.0f), a.value_or(1.0f)));
    };
    hudApi["textWidth"] = [](const std::string& text, float size) { return HudCanvas::textWidth(text, size); };

    // ---- events (the same bus C++ uses, by name)
    sol::table eventsApi = lua.create_named_table("events");
    eventsApi["publish"] = [this](const std::string& name, sol::optional<sol::object> data) {
        events.publish(NamedEvent{name, data ? toJson(*data) : Json(nullptr)});
    };
    eventsApi["subscribe"] = [this](const std::string& name, sol::protected_function handler) {
        namedHandlers.emplace_back(name, std::move(handler));
    };
    subscriptions.push_back(events.subscribe<NamedEvent>([this](const NamedEvent& e) {
        for (auto& [name, handler] : namedHandlers) {
            if (name != e.name) continue;
            budget = InstructionBudget;
            const auto result = handler(toLua(e.data));
            if (!result.valid()) {
                const sol::error error = result;
                ENGINE_ERROR("Script error in a handler for event \"", name, "\": ", error.what());
                ++errors;
            }
        }
    }));
    subscriptions.push_back(events.subscribe<CollisionBegan>([this](const CollisionBegan& e) {
        onContact(e.a, e.b, true, e.trigger, e.normal);
        onContact(e.b, e.a, true, e.trigger, -e.normal);
    }));
    subscriptions.push_back(events.subscribe<CollisionEnded>([this](const CollisionEnded& e) {
        onContact(e.a, e.b, false, e.trigger, Vec3(0.0f));
        onContact(e.b, e.a, false, e.trigger, Vec3(0.0f));
    }));

    // ---- log, print, game
    const auto join = [](const sol::variadic_args& args) {
        std::string text;
        for (const auto& arg : args) {
            if (!text.empty()) text += ' ';
            text += arg.get_type() == sol::type::string ? arg.as<std::string>() : std::string(luaL_tolstring(arg.lua_state(), arg.stack_index(), nullptr));
            if (arg.get_type() != sol::type::string) lua_pop(arg.lua_state(), 1); // luaL_tolstring pushed a copy
        }
        return text;
    };
    sol::table logApi = lua.create_named_table("log");
    logApi["info"] = [join](sol::variadic_args args) { ENGINE_INFO("[lua] ", join(args)); };
    logApi["warn"] = [join](sol::variadic_args args) { ENGINE_WARN("[lua] ", join(args)); };
    logApi["error"] = [join](sol::variadic_args args) { ENGINE_ERROR("[lua] ", join(args)); };
    lua["print"] = [join](sol::variadic_args args) { ENGINE_INFO("[lua] ", join(args)); };
    sol::table gameApi = lua.create_named_table("game");
    gameApi["status"] = [this](const std::string& text) { status = text; };
    gameApi["time"] = [this]() { return time; };
    gameApi["restart"] = [this]() { restartRequested = true; };
}

// ---------------------------------------------------------------- scripts and instances

std::optional<sol::table> ScriptHost::Impl::loadScript(AssetId id, std::string* error) {
    const AssetRecord* record = registry.find(id);
    if (!record || record->type != AssetType::Script) {
        *error = "asset " + id.toString() + " isn't a known .lua script";
        return std::nullopt;
    }
    std::string text;
    if (!readTextFile(registry.absolutePath(*record), text)) {
        *error = "could not read " + record->path;
        return std::nullopt;
    }
    // "@path" as the chunk name makes every error message start "path:line:".
    budget = InstructionBudget;
    const sol::protected_function_result result = lua.safe_script(text, sol::script_pass_on_error, "@" + record->path);
    if (!result.valid()) {
        const sol::error e = result;
        *error = e.what();
        return std::nullopt;
    }
    const sol::object returned = result;
    if (returned.get_type() != sol::type::table) {
        *error = record->path + " must end with `return <table of functions>`";
        return std::nullopt;
    }
    return returned.as<sol::table>();
}

ScriptHost::Impl::Instance* ScriptHost::Impl::instanceFor(Entity e, const Script& script) {
    const SceneId id = scene.idOf(e);
    auto it = instances.find(id);
    if (it != instances.end() && it->second.script == script.script) return &it->second;

    Instance inst;
    inst.script = script.script;
    auto loaded = scripts.find(script.script);
    if (loaded == scripts.end()) {
        LoadedScript entry;
        std::string error;
        if (const AssetRecord* record = registry.find(script.script)) {
            std::error_code ec;
            entry.fileTime = std::filesystem::last_write_time(registry.absolutePath(*record), ec);
        }
        if (auto cls = loadScript(script.script, &error)) {
            entry.cls = *cls;
            entry.ok = true;
        } else {
            ENGINE_ERROR("Script ", scene.nameOf(e), ": ", error);
            ++errors;
        }
        loaded = scripts.emplace(script.script, std::move(entry)).first;
    }
    inst.self = lua.create_table();
    inst.self["entity"] = ref(e);
    inst.self["props"] = toLua(script.properties);
    inst.metatable = lua.create_table();
    inst.metatable["__index"] = loaded->second.ok ? sol::object(loaded->second.cls) : sol::object(sol::lua_nil);
    inst.self[sol::metatable_key] = inst.metatable;
    inst.broken = !loaded->second.ok;
    return &(instances[id] = std::move(inst));
}

// ---------------------------------------------------------------- ScriptHost

ScriptHost::ScriptHost(Scene& scene, const AssetRegistry& registry, const SceneSerializer& serializer, EventBus& events,
                       const InputBuffer& input, HudCanvas& hud, const ScriptPointer& pointer)
    : impl_(std::make_unique<Impl>(scene, registry, serializer, events, input, hud, pointer)) {
    impl_->bind();
}

ScriptHost::~ScriptHost() {
    for (const auto id : impl_->subscriptions) impl_->events.unsubscribe(id);
}

void ScriptHost::update(float dt) {
    Impl& h = *impl_;
    h.time += dt;
    // The HUD is immediate mode: each step's scripts draw it afresh. (A frame
    // that runs no step keeps showing the last one.)
    h.hud.clear();
    std::unordered_set<SceneId> alive;
    h.scene.registry().each<Script>([&](Entity e, Script& script) {
        const SceneId id = h.scene.idOf(e);
        alive.insert(id);
        Impl::Instance* inst = h.instanceFor(e, script);
        if (!inst->started && !inst->broken) {
            inst->started = true;
            h.call(id, *inst, "onStart");
        }
        // Look the instance up again: onStart may have spawned entities, and
        // the map may have moved it.
        auto it = h.instances.find(id);
        if (it != h.instances.end()) h.call(id, it->second, "onUpdate", dt);
    });
    // Entities that lost their Script (or were destroyed outside scripts).
    for (auto it = h.instances.begin(); it != h.instances.end();) {
        it = alive.count(it->first) ? std::next(it) : h.instances.erase(it);
    }
}

void ScriptHost::flushDestroyed() {
    Impl& h = *impl_;
    std::vector<SceneId> ids = std::move(h.pendingDestroy);
    h.pendingDestroy.clear();
    for (SceneId id : ids) {
        const Entity e = h.scene.findById(id);
        if (e.isNull()) continue; // destroyed twice in one step
        // onDestroy for the entity and everything under it, then remove them.
        std::vector<Entity> stack{e};
        while (!stack.empty()) {
            const Entity current = stack.back();
            stack.pop_back();
            const SceneId cid = h.scene.idOf(current);
            if (auto it = h.instances.find(cid); it != h.instances.end()) {
                h.call(cid, it->second, "onDestroy");
                h.instances.erase(cid);
            }
            for (Entity child : h.scene.childrenOf(current)) stack.push_back(child);
        }
        h.scene.destroyEntity(e);
    }
}

void ScriptHost::reloadIfChanged(double frameSeconds) {
    Impl& h = *impl_;
    h.watchTimer += frameSeconds;
    if (h.watchTimer < 0.5) return;
    h.watchTimer = 0.0;
    for (auto& [id, loaded] : h.scripts) {
        const AssetRecord* record = h.registry.find(id);
        if (!record) continue;
        std::error_code ec;
        const auto fileTime = std::filesystem::last_write_time(h.registry.absolutePath(*record), ec);
        if (ec || fileTime == loaded.fileTime) continue;
        loaded.fileTime = fileTime; // don't retry a broken file every half second
        std::string error;
        const auto cls = h.loadScript(id, &error);
        if (!cls) {
            ENGINE_ERROR("Reload of ", record->path, " failed, keeping the previous version: ", error);
            continue;
        }
        loaded.cls = *cls;
        loaded.ok = true;
        // Point every instance at the new functions. Their `self` tables (and
        // so all their state) stay as they were: a hot reload, not a restart.
        for (auto& [entityId, inst] : h.instances) {
            if (inst.script != id) continue;
            inst.metatable["__index"] = loaded.cls;
            inst.broken = false;
            h.call(entityId, inst, "onReload");
        }
        ENGINE_INFO("Reloaded ", record->path);
    }
}

bool ScriptHost::run(const std::string& code, std::string* error) {
    impl_->budget = InstructionBudget;
    const auto result = impl_->lua.safe_script(code, sol::script_pass_on_error, "@console");
    if (!result.valid()) {
        const sol::error e = result;
        if (error) *error = e.what();
        return false;
    }
    return true;
}

const std::string& ScriptHost::status() const { return impl_->status; }
double ScriptHost::time() const { return impl_->time; }
int ScriptHost::errorCount() const { return impl_->errors; }

bool ScriptHost::takeRestartRequest() {
    const bool requested = impl_->restartRequested;
    impl_->restartRequested = false;
    return requested;
}

} // namespace Engine
