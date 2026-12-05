// Tests for Lua scripting and the game runtime. Each test writes a few small
// .lua files into a temporary assets folder, then runs fixed steps. No window
// or GPU: scripts only touch scene data.

#include "core/Log.h"
#include "core/Paths.h"
#include "scripting/GameRuntime.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace Engine;

namespace {

constexpr float Dt = 1.0f / 60.0f;

// Everything a script test needs: a temp asset folder, a scene and a runtime.
class World {
public:
    World() {
        root_ = fs::temp_directory_path() / ("xordor_scripts_" + AssetId::generate().toString());
        fs::create_directories(root_ / "scripts");
        sink_ = Log::addSink([this](const LogRecord& r) {
            if (r.level >= LogLevel::Warn) errors.push_back(std::string(r.message));
        });
    }
    ~World() {
        runtime.reset();
        Log::removeSink(sink_);
        std::error_code ec;
        fs::remove_all(root_, ec);
    }

    void write(const std::string& name, const std::string& code) {
        std::ofstream(root_ / "scripts" / name, std::ios::binary) << code;
    }
    // Call after writing scripts: scans them and makes the runtime.
    void start() {
        registry = std::make_unique<AssetRegistry>(root_.string());
        registry->scan();
        serializer = std::make_unique<SceneSerializer>(registry.get());
        runtime = std::make_unique<GameRuntime>(scene, *registry, *serializer);
    }
    Entity withScript(const std::string& name, const std::string& script, Json props = Json::object()) {
        const Entity e = scene.createEntity(name);
        Script& s = scene.add<Script>(e);
        s.script = registry->idForPath("scripts/" + script);
        s.properties = std::move(props);
        return e;
    }
    void steps(int n) {
        for (int i = 0; i < n; ++i) runtime->fixedStep(Dt);
    }
    // Rewrites a script and makes sure its file time changes, then lets the
    // runtime's watcher notice (it checks every half second).
    void edit(const std::string& name, const std::string& code) {
        const fs::path p = root_ / "scripts" / name;
        const auto before = fs::last_write_time(p);
        write(name, code);
        fs::last_write_time(p, before + std::chrono::seconds(2));
        Input input;
        runtime->frame(input, 1.0);
    }
    bool logged(const std::string& text) const {
        for (const auto& e : errors) if (e.find(text) != std::string::npos) return true;
        return false;
    }

    Scene scene;
    std::unique_ptr<AssetRegistry> registry;
    std::unique_ptr<SceneSerializer> serializer;
    std::unique_ptr<GameRuntime> runtime;
    std::vector<std::string> errors;

private:
    fs::path root_;
    int sink_ = -1;
};

} // namespace

TEST_SUITE("scripting") {
    TEST_CASE("onStart runs once, onUpdate every step, and scripts move their entity") {
        World w;
        w.write("mover.lua", R"(
            local Mover = {}
            function Mover:onStart() self.starts = (self.starts or 0) + 1 end
            function Mover:onUpdate(dt)
                self.entity:translate(Vec3.new(1, 0, 0) * dt * 60)  -- 1 m per step
                self.entity.color = Vec3.new(0, self.starts, 0)
            end
            return Mover)");
        w.start();
        const Entity e = w.withScript("Mover", "mover.lua");
        w.steps(3);
        CHECK(w.scene.get<Transform>(e).position.x == doctest::Approx(3.0f));
        w.scene.add<MeshRenderer>(e);
        w.steps(1);
        CHECK(w.scene.get<MeshRenderer>(e).material.baseColor.y == 1.0f); // onStart ran once
        CHECK(w.runtime->scripts().errorCount() == 0);
    }

    TEST_CASE("properties reach self.props; [x, y, z] arrives as a Vec3") {
        World w;
        w.write("props.lua", R"(
            local P = {}
            function P:onStart()
                self.entity.position = self.props.offset * self.props.factor
                game.status(self.props.label)
            end
            return P)");
        w.start();
        const Entity e = w.withScript("P", "props.lua", Json{{"offset", {1, 2, 3}}, {"factor", 2}, {"label", "hello"}});
        w.steps(1);
        CHECK(Math::nearlyEqual(w.scene.get<Transform>(e).position, Vec3(2, 4, 6)));
        CHECK(w.runtime->status() == "hello");
    }

    TEST_CASE("a runtime error names file and line, pauses only that entity") {
        World w;
        w.write("bad.lua", "local B = {}\nfunction B:onUpdate(dt)\n  local x = nil + 1\nend\nreturn B");
        w.write("good.lua", "local G = {}\nfunction G:onUpdate(dt) self.entity:translate(Vec3.new(0, 1, 0)) end\nreturn G");
        w.start();
        w.withScript("Bad", "bad.lua");
        const Entity good = w.withScript("Good", "good.lua");
        w.steps(5);
        CHECK(w.runtime->scripts().errorCount() == 1); // logged once, not every step
        CHECK(w.logged("scripts/bad.lua:3"));
        CHECK(w.scene.get<Transform>(good).position.y == doctest::Approx(5.0f)); // unaffected
    }

    TEST_CASE("a syntax error or a missing return is reported, not a crash") {
        World w;
        w.write("syntax.lua", "local S = {\nfunction S:onUpdate( end\nreturn S");
        w.write("noreturn.lua", "local N = {}");
        w.start();
        w.withScript("A", "syntax.lua");
        w.withScript("B", "noreturn.lua");
        w.steps(2);
        CHECK(w.logged("scripts/syntax.lua:"));
        CHECK(w.logged("must end with `return"));
    }

    TEST_CASE("an endless loop is stopped") {
        World w;
        w.write("loop.lua", "local L = {}\nfunction L:onUpdate() while true do end end\nreturn L");
        w.start();
        w.withScript("Loop", "loop.lua");
        w.steps(1); // returns at all: the guard worked
        CHECK(w.logged("ran too long"));
    }

    TEST_CASE("hot reload swaps the functions and keeps each instance's state") {
        World w;
        w.write("counter.lua", R"(
            local C = {}
            function C:onUpdate() self.count = (self.count or 0) + 1; self.entity.position = Vec3.new(self.count, 0, 0) end
            return C)");
        w.start();
        const Entity e = w.withScript("Counter", "counter.lua");
        w.steps(3);
        CHECK(w.scene.get<Transform>(e).position.x == 3.0f);
        w.edit("counter.lua", R"(
            local C = {}
            function C:onUpdate() self.count = self.count + 10; self.entity.position = Vec3.new(self.count, 0, 0) end
            function C:onReload() self.reloaded = true end
            return C)");
        w.steps(1);
        CHECK(w.scene.get<Transform>(e).position.x == 13.0f); // 3 from before, +10 from the new code
        // A broken edit keeps the last good version running.
        w.edit("counter.lua", "this is not lua");
        w.steps(1);
        CHECK(w.scene.get<Transform>(e).position.x == 23.0f);
        CHECK(w.logged("keeping the previous version"));
    }

    TEST_CASE("destroy happens at the end of the step, after onDestroy") {
        World w;
        w.write("fragile.lua", R"(
            local F = {}
            function F:onUpdate()
                self.entity:destroy()
                self.entity.position = Vec3.new(9, 9, 9)  -- still fine: it's gone only after the step
            end
            function F:onDestroy() game.status("bye from " .. self.entity:name()) end
            return F)");
        w.start();
        const Entity e = w.withScript("Glass", "fragile.lua");
        const SceneId id = w.scene.idOf(e);
        w.steps(1);
        CHECK(w.scene.findById(id).isNull());
        CHECK(w.runtime->status() == "bye from Glass");
        CHECK(w.runtime->scripts().errorCount() == 0);
    }

    TEST_CASE("scene.spawn and scene.find; spawned entities start next step") {
        World w;
        w.write("spawner.lua", R"(
            local S = {}
            function S:onStart()
                local b = scene.spawn{ name = "Bullet", transform = { position = Vec3.new(1, 2, 3) },
                                       meshRenderer = { mesh = "builtin:sphere" }, rigidBody = { gravityScale = 0 } }
                assert(scene.find("Bullet") == b)
                assert(scene.find("Nobody") == nil)
            end
            return S)");
        w.start();
        w.withScript("Gun", "spawner.lua");
        w.steps(1);
        const Entity bullet = w.scene.findByName("Bullet");
        REQUIRE_FALSE(bullet.isNull());
        CHECK(Math::nearlyEqual(w.scene.get<Transform>(bullet).position, Vec3(1, 2, 3)));
        CHECK(w.scene.get<MeshRenderer>(bullet).mesh == BuiltinAssets::Sphere);
        CHECK(w.scene.has<RigidBody>(bullet));
        CHECK(w.runtime->scripts().errorCount() == 0);
    }

    TEST_CASE("collision and trigger callbacks, with the other entity") {
        World w;
        w.write("faller.lua", R"(
            local F = {}
            function F:onCollisionEnter(other, normal)
                game.status("landed on " .. other:name() .. " pushed " .. tostring(normal.y > 0.5))
            end
            function F:onTriggerEnter(other) events.publish("zone", { who = other:name() }) end
            return F)");
        w.start();
        const Entity floor = w.scene.createEntity("Floor");
        w.scene.get<Transform>(floor).position = Vec3(0.0f, -0.5f, 0.0f);
        w.scene.add<Collider>(floor).halfExtents = Vec3(5.0f, 0.5f, 5.0f);
        const Entity zone = w.scene.createEntity("Zone");
        w.scene.get<Transform>(zone).position = Vec3(0.0f, 1.5f, 0.0f);
        w.scene.add<Collider>(zone).isTrigger = true;
        const Entity box = w.withScript("Box", "faller.lua");
        w.scene.get<Transform>(box).position = Vec3(0.0f, 3.0f, 0.0f);
        w.scene.add<Collider>(box);
        w.scene.add<RigidBody>(box);
        std::string zoneVisitor;
        w.runtime->events().subscribe<NamedEvent>([&](const NamedEvent& e) {
            if (e.name == "zone") zoneVisitor = e.data["who"];
        });
        w.steps(120);
        CHECK(w.runtime->status() == "landed on Floor pushed true");
        CHECK(zoneVisitor == "Zone"); // a C++ listener heard the script's event
    }

    TEST_CASE("an entity spawned already touching something still gets its enter callback") {
        // Found by playing: bullets fired point-blank into an enemy did nothing,
        // because the bullet's script didn't exist yet when the contact began.
        World w;
        w.write("gun.lua", R"(
            local G = {}
            function G:onStart()
                scene.spawn{ name = "Shot", collider = { shape = "sphere", radius = 0.5, isTrigger = true },
                             script = { script = "scripts/shot.lua" } }
            end
            return G)");
        w.write("shot.lua", R"(
            local S = {}
            function S:onStart() self.ready = true end
            function S:onTriggerEnter(other) game.status("hit " .. other:name() .. " ready=" .. tostring(self.ready)) end
            return S)");
        w.start();
        const Entity target = w.scene.createEntity("Target");
        w.scene.add<Collider>(target); // at the origin, where the shot appears
        w.withScript("Gun", "gun.lua");
        w.steps(1);
        CHECK(w.runtime->status() == "hit Target ready=true"); // onStart ran first, then the callback
    }

    TEST_CASE("input: a key press reaches exactly one step; unknown names are errors") {
        World w;
        w.write("jumper.lua", R"(
            local J = {}
            function J:onUpdate() if input.pressed("Space") then self.jumps = (self.jumps or 0) + 1 end
                                  game.status(tostring(self.jumps or 0)) end
            return J)");
        w.write("typo.lua", "local T = {}\nfunction T:onUpdate() return input.down(\"Spcae\") end\nreturn T");
        w.start();
        w.withScript("J", "jumper.lua");
        Input input;
        input.onKey(Key::Space, true);
        w.runtime->frame(input, Dt);
        w.steps(3); // three steps in one frame: still one jump
        CHECK(w.runtime->status() == "1");
        w.withScript("T", "typo.lua");
        w.steps(1);
        CHECK(w.logged("unknown key name \"Spcae\""));
    }

    TEST_CASE("using a destroyed entity is an error message, not a crash") {
        World w;
        w.write("holder.lua", R"(
            local H = {}
            function H:onStart() self.other = scene.find("Victim") end
            function H:onUpdate() local n = self.other:name() end
            return H)");
        w.start();
        const Entity victim = w.scene.createEntity("Victim");
        w.withScript("Holder", "holder.lua");
        w.steps(1);
        w.scene.destroyEntity(victim);
        w.steps(1);
        CHECK(w.logged("no longer exists"));
    }

    TEST_CASE("the playground level plays: the player lands, jumps, and collects a coin") {
        // The real assets: the shipped scene and scripts, not test stand-ins.
        AssetRegistry registry(assetDirectory());
        registry.scan();
        const SceneSerializer serializer(&registry);
        Scene scene;
        std::string error;
        REQUIRE_MESSAGE(serializer.load(assetDirectory() + "/scenes/playground.scene.json", scene, &error), error);
        GameRuntime runtime(scene, registry, serializer);
        const Entity player = scene.findByName("Player");
        REQUIRE_FALSE(player.isNull());
        Input input;
        const auto frame = [&](int steps) {
            runtime.frame(input, steps * Dt);
            for (int i = 0; i < steps; ++i) runtime.fixedStep(Dt);
            input.endFrame();
        };

        frame(60); // settle on the ground
        CHECK(scene.get<RigidBody>(player).onGround);
        const float groundY = scene.worldPosition(player).y;
        CHECK(groundY == doctest::Approx(0.8f).epsilon(0.02)); // a 1.6 m tall box standing on y = 0

        input.onKey(Key::Space, true); // jump
        frame(1);
        input.onKey(Key::Space, false);
        frame(12);
        CHECK(scene.worldPosition(player).y > groundY + 1.0f);
        frame(90); // and back down
        CHECK(scene.get<RigidBody>(player).onGround);

        // Run "forward" (away from the camera, -Z): Coin 3 sits 5 m ahead.
        input.onKey(Key::W, true);
        for (int i = 0; i < 10; ++i) frame(10);
        input.onKey(Key::W, false);
        frame(1);
        CHECK(scene.findByName("Coin 3").isNull()); // collected, and destroyed
        CHECK(runtime.status().rfind("Coins: 1 / 10", 0) == 0);
        CHECK(runtime.scripts().errorCount() == 0);
    }

    TEST_CASE("the arena shooter plays: aiming kills enemies, waves advance, the HUD shows the score") {
        AssetRegistry registry(assetDirectory());
        registry.scan();
        const SceneSerializer serializer(&registry);
        Scene scene;
        std::string error;
        REQUIRE_MESSAGE(serializer.load(assetDirectory() + "/scenes/arena.scene.json", scene, &error), error);
        GameRuntime runtime(scene, registry, serializer);
        Input input;
        input.onMouseButton(MouseButton::Left, true); // hold the trigger down the whole time

        // A stand-in for a player with a mouse: every frame, aim straight down
        // at an enemy (the first one the scene finds).
        int frames = 0;
        for (; frames < 60 * 120; ++frames) { // at most two minutes of game time
            ScriptPointer pointer;
            const Entity enemy = scene.findByName("Enemy");
            if (!enemy.isNull()) {
                const Vec3 p = scene.worldPosition(enemy);
                pointer.valid = true;
                pointer.hud = Vec2(640.0f, 360.0f);
                pointer.ray = Ray{Vec3(p.x, 20.0f, p.z), Vec3(0.0f, -1.0f, 0.0f)};
            }
            runtime.setPointer(pointer);
            runtime.frame(input, Dt);
            runtime.fixedStep(Dt);
            input.endFrame();
            const std::string status = runtime.status();
            if (status.rfind("WON", 0) == 0 || status.rfind("LOST", 0) == 0) break;
        }
        const std::string status = runtime.status();
        MESSAGE("after ", frames, " steps: ", status);
        CHECK(runtime.scripts().errorCount() == 0);
        // At least the first wave fell to the aim-bot, and points were scored.
        CHECK(status.find("wave 1/4") == std::string::npos);
        CHECK(status.find("score 0") == std::string::npos);
        // The HUD has the director's score and the player's health bar text.
        bool sawScore = false, sawHealth = false;
        for (const HudCommand& c : runtime.hud().commands) {
            sawScore |= c.text.rfind("SCORE", 0) == 0;
            sawHealth |= c.text.rfind("HEALTH", 0) == 0;
        }
        CHECK(sawScore);
        CHECK(sawHealth);
    }
}
