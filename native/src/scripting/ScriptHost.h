#pragma once
// ScriptHost: runs the Lua scripts attached to entities (Script component).
//
// A script is a .lua asset that returns a table of functions, its "class":
//
//   -- assets/scripts/coin.lua
//   local Coin = {}
//   function Coin:onStart()            self.turn = self.props.spin or 90 end
//   function Coin:onUpdate(dt)         self.entity:rotate(0, self.turn * dt, 0) end
//   function Coin:onTriggerEnter(other)
//       if other:name() == "Player" then self.entity:destroy() end
//   end
//   return Coin
//
// Each entity with a Script gets its own instance: a table `self` with
//   self.entity   this entity (move it, read its velocity, destroy it...)
//   self.props    the Script component's properties, editable per entity
// whose missing fields are looked up in the class table (a Lua metatable).
//
// Scripts can also call each other: other:send("takeDamage", 10) calls
// takeDamage(self, 10) on the other entity's script, if it has one.
//
// Callbacks, all optional:
//   onStart(self)                 once, before the first onUpdate
//   onUpdate(self, dt)            every fixed step (dt is always the same)
//   onCollisionEnter(self, other, normal) / onCollisionExit(self, other)
//   onTriggerEnter(self, other) / onTriggerExit(self, other)
//   onDestroy(self)               before the entity goes away
//   onReload(self)                after the script file was edited and reloaded
//
// The script API (globals): Vec3, scene, input, events, log, game, plus
// Lua's base, math, string and table libraries. See docs/phase-6.md for the
// full list. Files and the OS (io, os) are left out on purpose: game scripts
// shouldn't touch them.
//
// Safety: every call into a script is protected. An error is logged once with
// file and line, and that entity's script stops until the file is fixed
// (it reloads by itself when saved). A script stuck in an endless loop is
// stopped after a few million instructions instead of freezing the program.
//
// sol2's headers are large and slow to compile, so they stay inside
// ScriptHost.cpp behind a pointer to a private implementation ("pimpl");
// files that include this header never see them.

#include "assets/AssetRegistry.h"
#include "assets/SceneSerializer.h"
#include "core/Geometry.h"
#include "core/InputBuffer.h"
#include "render/Hud.h"
#include "scene/Events.h"
#include "scene/Scene.h"

#include <memory>
#include <string>

namespace Engine {

// Where the mouse is, as the host program sees it. Scripts use it to aim:
// input.mousePosition() (HUD units) and input.mouseRay() (a ray from the
// camera through the cursor into the world).
struct ScriptPointer {
    bool valid = false; // false: the mouse isn't over the game view
    Vec2 hud{0.0f};
    Ray ray;
};

class ScriptHost {
public:
    // None of these are owned; all must outlive the host.
    ScriptHost(Scene& scene, const AssetRegistry& registry, const SceneSerializer& serializer, EventBus& events,
               const InputBuffer& input, HudCanvas& hud, const ScriptPointer& pointer);
    ~ScriptHost();
    ScriptHost(const ScriptHost&) = delete;
    ScriptHost& operator=(const ScriptHost&) = delete;

    // One fixed step: starts new script instances, calls onUpdate on all.
    void update(float dt);
    // Destroys entities that scripts asked to destroy during the step (after
    // onDestroy). Called once per step at a safe point, after events.
    void flushDestroyed();
    // Checks script files twice a second and reloads the ones that changed.
    void reloadIfChanged(double frameSeconds);
    // Runs a piece of Lua in the shared state (tests, a console). Returns
    // false and sets *error on failure.
    bool run(const std::string& code, std::string* error = nullptr);

    // What scripts set with game.status("..."); shown by the host program.
    const std::string& status() const;
    // Seconds of game time (sum of fixed steps) since the host was made.
    double time() const;
    // Number of script errors so far (each failing instance counts once).
    int errorCount() const;
    // A script called game.restart(); the host program decides what that
    // means (reload the scene). Reading it clears it.
    bool takeRestartRequest();

    struct Impl; // defined in ScriptHost.cpp

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace Engine
