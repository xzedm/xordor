# Phase 6: Gameplay

**Status: done.** It builds, the tests pass, and the game runs (checked on Linux with Mesa's software OpenGL driver: GCC 13 Debug and Clang 18 Release builds with warnings as errors, a GCC build under AddressSanitizer and UndefinedBehaviorSanitizer, all 18 test suites with 170 unit tests and 9 GPU tests, and both the `game` program and the editor's Play mode driven with real keyboard input: running, jumping, collecting coins, then Stop restoring the scene untouched).

![The playground level in the game player: the blue player, coins, crate steps, barrels and the red sweeper](images/phase-6-game.png)

![Play mode in the editor: the viewport runs the level through the game camera, with the score from the scripts](images/phase-6-editor-play.png)

## Plan

**Goal:** make scenes *playable*. Lua scripts on entities, a physics step that stops things passing through each other, events for collisions and for anything a game wants to announce, a player controller, and a Play button in the editor.

| Piece | File | What it does |
|---|---|---|
| Collision response math | `core/Geometry.h/.cpp` | `penetration()`: the shortest push that separates two boxes / spheres |
| Physics | `scene/Physics.h/.cpp`, `Components.h` | `RigidBody` (velocity, gravity scale, kinematic), trigger colliders, `PhysicsWorld::step` |
| Events | `scene/Events.h/.cpp` | `EventBus` (typed, queued), `ContactTracker` (began / ended from contact lists), `NamedEvent` for games |
| Input for gameplay | `core/InputBuffer.h/.cpp`, `Application` | Presses buffered per frame, consumed per fixed step; new `onBeginFrame` hook |
| Scripting | `scripting/ScriptHost.h/.cpp` | Lua 5.4 + sol2: script instances, the API, error isolation, endless-loop guard, hot reload |
| Runtime | `scripting/GameRuntime.h/.cpp` | Scripts → physics → contacts → events → destroys, in one fixed order |
| Game player | `game/main.cpp` | `game`: runs a scene like a shipped game (R restarts) |
| Editor Play | `editor/EditorApp.cpp`, `ViewportPanel.cpp` | F5 plays in the viewport through the game camera; Stop restores a snapshot |
| Scripts | `assets/scripts/*.lua` | `player`, `camera_follow`, `coin`, `spinner`, `patrol` |
| Level | `assets/scenes/playground.scene.json`, `tools/make_playground.py` | A small level to run, jump and collect coins in |
| Assets / serializer | `assets/` | `.lua` files are assets; `rigidBody`, `script`, `collider.isTrigger` are saved |
| Tests | `tests/physics_tests.cpp`, `scripting_tests.cpp`, geometry | Physics, events, input buffering, every scripting feature, and the real level played headless |

**Libraries:** Lua 5.4.7 (compiled from its C sources) and sol2 3.5.0 (header-only). One finding: with Clang 18, every sol2 version fails to compile member-variable bindings (`"x", &Vec3::x`). The compiler can't take the address of a function template whose `noexcept` depends on a template argument. The engine binds fields as `sol::property(getter, setter)` instead, which compiles on both compilers and reads more plainly.

## Files that changed

```
native/
├── CMakeLists.txt  cmake/Dependencies.cmake    + Lua, sol2, scripting sources, src/game
├── assets/scripts/*.lua (+ .meta)              new: player, camera_follow, coin, spinner, patrol
├── assets/scenes/playground.scene.json (+ .meta)  new level
├── tools/make_playground.py                    new: writes the level
├── src/core/Geometry.h/.cpp                    + Penetration, penetration()
├── src/core/InputBuffer.h/.cpp                 new
├── src/core/Application.h/.cpp                 + onBeginFrame
├── src/scene/Physics.h/.cpp  Events.h/.cpp     new
├── src/scene/Components.h                      + RigidBody, Script, Collider::isTrigger
├── src/scene/Collision.h/.cpp                  + penetration(WorldCollider, WorldCollider)
├── src/scripting/                              new: ScriptHost, GameRuntime
├── src/game/main.cpp  CMakeLists.txt           new: the game player
├── src/assets/                                 .lua assets; rigidBody / script / isTrigger saved
├── src/editor/                                 Play / Stop, script asset slots, [lua] in Content
├── docs/phase-6.md, images/                    new; README, ARCHITECTURE, phase-5.md updated
└── tests/physics_tests.cpp  scripting_tests.cpp (new), geometry_tests.cpp
```

## Build and run

Same commands as before; the first configure also downloads Lua and sol2.

| | Commands |
|---|---|
| Windows (Developer PowerShell for VS 2022) | `cmake -S . -B build` · `cmake --build build --config Debug` · `.\build\bin\Debug\game.exe` |
| macOS | `cmake -S . -B build` · `cmake --build build` · `./build/bin/game` |
| Linux | `cmake -S . -B build` · `cmake --build build -j` · `./build/bin/game` |

- `game` plays `scenes/playground.scene.json` (or a scene you name). **WASD** run, **Space** jump, **Shift** sprint, **Q / E** swing the camera, **R** restart, **F12** screenshot, **Esc** quit.
- `editor` now opens the playground. **F5** (or the green Play button) runs it in the viewport. Keep the mouse over the viewport for the game's keys. **F5** or **Esc** stops, and the scene is restored exactly. Untick "Game camera" while playing to watch from the editor camera.
- Try hot reload: run `game`, open `assets/scripts/coin.lua`, change `spin` or the bob height, and save. The coins change within half a second, still where they were. Then put a typo in it: the log names the file and line, the last good version keeps running, and fixing the typo picks up again.

## How it works

### 1. One fixed step

```
frame:   pollEvents → onBeginFrame: InputBuffer.captureFrame, reload edited scripts
         → fixed steps (0..N) → render (blended by alpha)

GameRuntime::fixedStep(dt)
  1. scene.beginFixedStep()       remember transforms (for smooth rendering)
  2. scripts.update(dt)           onStart (once) / onUpdate: gameplay decides
  3. physics.step(dt)             gravity, movement, push apart → contact list
  4. contacts.update(...)         compare with last step → CollisionBegan / CollisionEnded
  5. events.dispatch()            onCollisionEnter / onTriggerEnter / named events, in order
  6. scripts.flushDestroyed()     entities scripts destroyed go away now (after onDestroy)
  7. input.consumeStep()          this step's key presses are used up
```

The game program and the editor's Play mode both call exactly this, so a level behaves the same in both. The order matters. Scripts set velocities, then physics resolves them, then scripts hear about the collisions that resulted. Destruction waits until step 6, so nothing is removed while a loop is walking the scene.

### 2. Physics: integrate, then push apart

```
velocity += gravity × dt
position += velocity × dt                        (semi-implicit Euler: simple and stable enough)
repeat a few times:
    for each overlapping pair (at least one dynamic, neither a trigger):
        p = penetration(a, b)                    shortest push: axis of least overlap
        move the dynamic one by p                (two dynamic bodies: half each)
        velocity -= min(0, velocity·normal) × normal   ← only the part going *into* the surface
        normal pointing up → onGround = true
```

Removing just the *into-the-surface* part of the velocity is what makes a character slide along a wall at an angle instead of sticking to it, and stop falling on the floor without bouncing. **Kinematic** bodies (the red sweeper) are moved by scripts only, but still shove dynamic bodies out of their way. **Triggers** (the coins) detect overlaps and push nothing.

`penetration()` for boxes picks the axis where the two boxes overlap least, because that's the cheapest way out. A crate sunk 10 cm into the floor is pushed 10 cm up, not 4 m sideways. For a sphere it's the line from the box's nearest point to the sphere's center, with a special case when the center is inside the box.

### 3. Events: queued, typed, and "began / ended"

`EventBus` delivers plain structs (`CollisionBegan`, `NamedEvent`...) to whoever subscribed to that type. `publish` only queues; `dispatch` delivers in order at a safe point. Handlers may publish more, which is delivered in the same dispatch, up to a round limit that stops a handler re-publishing its own event forever.

The physics step reports *who touches whom now*, but games care about *changes*: play the landing sound once, not 60 times a second. `ContactTracker` compares each step's pairs with the previous step's (keyed by `SceneId`, smaller first) and publishes `CollisionBegan` / `CollisionEnded`. This was exercise 2 back in Phase 3.

Coins and the player never refer to each other. The coin publishes `coinCollected {value}`; the player script subscribed to that name and keeps the score. Any other script, or C++ (the tests do), can listen too.

### 4. Input that fixed steps can trust

Phase 1 found that "pressed this frame?" asked inside a fixed step is wrong both ways: zero steps in a frame misses the press, two steps see it twice. `InputBuffer` generalizes Phase 1's `jumpQueued_` fix. Each frame (in the new `Application::onBeginFrame`, *before* the steps) presses are added to a buffer, and each step clears it after use. A tap is seen by exactly one step, and a test checks three steps in one frame give one jump. Mouse movement is summed the same way.

### 5. Scripts: classes, instances, metatables

```lua
local Coin = {}                                   -- the "class": a table of functions
function Coin:onUpdate(dt) self.entity:rotateAround(Vec3.new(0, 1, 0), 120 * dt) end
return Coin
```

Each entity with a `script` component gets an instance: a fresh table `self` holding `self.entity` and `self.props` (the component's properties). Its *metatable* says "look up anything missing in the class". `self:onUpdate(dt)` therefore finds the class's function, while `self.count = 3` stores per-entity state.

**Hot reload.** When the file changes, the host runs it again to get a new class table and points every instance's metatable at it. The `self` tables are untouched, so state survives: a counter at 3 keeps counting from 3 with the new code (tested). If the new file has an error, the old class stays.

**Errors are contained.** Every call goes through a protected call. An error is logged once, starting with `scripts/coin.lua:12:` (because the chunk is loaded with the name `@scripts/coin.lua`), and only *that entity's* script pauses, until the file is saved again. A Lua instruction hook counts instructions and stops a script after 50 million in one call, so `while true do end` produces an error message instead of a frozen editor. Using a destroyed entity is an error message too, because `Entity` holds a `SceneId`, not a pointer.

**The API**, as globals:

| Global | Functions |
|---|---|
| `Vec3` | `Vec3.new(x, y, z)`, `.x .y .z`, `+ - * /`, `:length()`, `:normalized()`, `:dot(b)`, `:cross(b)`, `:lerp(b, t)`, `Vec3.distance(a, b)` |
| `self.entity` (and any `Entity`) | `.position .rotation .scale` (local; rotation in degrees), `.velocity` (needs rigidBody), `.color`, `.visible`, `:worldPosition()`, `:forward()`, `:right()`, `:translate(v)`, `:rotate(p, y, r)`, `:rotateAround(axis, deg)`, `:lookAt(point)`, `:onGround()`, `:child(name)`, `:parent()`, `:name()`, `:valid()`, `:destroy()` |
| `scene` | `scene.find(name)`, `scene.spawn{ name = ..., transform = {...}, meshRenderer = { mesh = "builtin:sphere" }, ... }`: the same components as a scene file; asset paths are turned into ids |
| `input` | `input.down("W")`, `input.pressed("Space")`, `input.mouseDown(0)`, `input.mousePressed(0)`, `input.mouseDelta()` |
| `events` | `events.publish(name, table)`, `events.subscribe(name, function(data) ... end)` |
| `log`, `print` | `log.info(...)`, `log.warn(...)`, `log.error(...)`; `print` goes to the log |
| `game` | `game.status(text)` (shown in the title / viewport), `game.time()` |

Lua's `base`, `math`, `string` and `table` libraries are available. `io` and `os` are deliberately left out.

**Properties** are JSON in the scene file and editable in the inspector. `[x, y, z]` arrives in Lua as a `Vec3`, and whole numbers stay whole numbers. Lua 5.4 distinguishes `10` from `10.0`, and the first version printed "Coins: 1.0 / 10.0".

**Compile times.** sol2's headers take seconds to compile per file, so only `ScriptHost.cpp` includes them. `ScriptHost.h` exposes a pointer to a private `Impl` (the "pimpl" idiom) and nothing from sol2.

### 6. The player controller (in Lua)

The player is an *unrotated* physics box with a visible child "Model" that turns to face the run direction. A box collider that rotated would change its axis-aligned size as the player turned, and jitter against walls. Each step, `player.lua`:
1. Takes the camera's forward direction flattened onto the ground (so W means "away from the camera"), and the right direction from it.
2. Sets the horizontal velocity directly for snappy control, and keeps the vertical velocity from physics.
3. Jumps when `input.pressed("Space")` and `onGround()`.
4. Respawns after falling below y = −15.

`camera_follow.lua` eases toward a point behind and above the player, a fixed fraction of the remaining distance per step, and looks at it. Because both run in fixed steps and rendering blends between steps, the motion is smooth at any frame rate.

### 7. Play mode in the editor

```
Play:  snapshot = serializer.toJson(scene);  runtime = GameRuntime(scene)
       ... fixed steps run the scene; the viewport looks through its camera ...
Stop:  runtime.reset();  serializer.fromJson(snapshot, scene)
```

The snapshot is the same JSON a scene file holds, so restoring it is just loading. While playing, editor commands apply but aren't recorded, undo is off, saving is refused, and plain keys go to the game (only F5 / Esc are the editor's). The viewport gets an orange frame and a reminder. Scripts only receive keys while the mouse is over the viewport, so typing in the inspector doesn't steer the player.

## Exercises

1. **A moving platform.** Write `platform.lua` for a kinematic box that patrols up and down, and make the player *ride* it: in `onUpdate`, remember the platform's movement this step, and in the player's script, add it to the player's position while standing on it. (`onCollisionEnter` / `onCollisionExit` tell you when the player is on it.) Why isn't the push from the kinematic body enough on its own?
2. **Coyote time and jump buffering.** Platformers feel better when a jump still works for 0.1 s after walking off a ledge, and a Space press 0.1 s *before* landing still jumps on landing. Add both to `player.lua` with two timers. The fixed `dt` makes this exact. Compare the feel with and without.
3. **A hazard and lives.** Add a `hazard.lua` trigger that publishes `playerHit`. The player loses a life and respawns; at zero, publish `gameOver`, and have a separate `ui.lua` script show it with `game.status`. Then add a C++ subscriber in `game/main.cpp` that restarts the scene two seconds after `gameOver`. That's the same event bus, crossing from Lua to C++.

## Known limitations and what comes next

- **Simple physics.** No rotation from collisions, friction, restitution (bounce) or continuous collision detection. A very fast small object can pass through a thin wall in one step. Rotated boxes use the axis-aligned box around them. Bullet or Jolt can replace `PhysicsWorld::step` behind the same call.
- **O(n²) collision pairs** each iteration: fine for a few hundred colliders (TODO: broad phase).
- **Rigid bodies should be top-level** (or under unrotated, unscaled parents): their velocity is in world space.
- **One script per entity.** Put more behavior in child entities, or call shared Lua modules (`require` isn't wired to the asset folder yet).
- **`events.subscribe` handlers live until the runtime ends**, even if the subscribing entity is destroyed (TODO: drop them with the entity).
- **No text UI in the game** beyond `game.status` in the window title or viewport. The shooter's HUD in Phase 7 will need a little text rendering.
- **Scripts reload; scenes and assets don't while playing.** Restart (R) to pick up a changed level.
- Tested on Linux with Mesa only; the Windows and macOS commands follow the same CMake flow but weren't run here.

**Next: [Phase 7, the sample game](phase-7.md).** A small arena shooter built only from the engine's public pieces: mouse-aim shooting with spawned projectiles, enemies with simple AI scripts, health and damage events, a HUD, waves, and a win / lose loop, as a scene plus scripts that open in the editor like any other.
