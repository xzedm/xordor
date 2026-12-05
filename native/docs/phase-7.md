# Phase 7: The sample game

**Status: done.** The arena shooter builds, its tests pass, and it plays (checked on Linux with Mesa's software OpenGL driver: GCC 13 Debug and Clang 18 Release builds with warnings as errors, a GCC build under AddressSanitizer and UndefinedBehaviorSanitizer, all 18 test suites with 172 unit tests and 10 GPU tests, and the game played with real mouse and keyboard input in both the `game` program and the editor's Play mode).

![The arena shooter: the player in blue, grunts closing in, bullets in flight, the HUD with wave, score and health](images/phase-7-game.png)

![The same game in the editor's Play mode, with the HUD drawn into the viewport and spawned entities appearing in the outliner](images/phase-7-editor-play.png)

## Plan

**Goal:** a small, complete, playable game built only from the engine's public pieces: a scene file, Lua scripts and assets. No game-specific C++. The engine gained exactly what a shooter needed and nothing else.

| Piece | File | What it does |
|---|---|---|
| HUD | `render/Hud.h/.cpp`, `assets/shaders/hud.*` | `HudCanvas` (plain data: rects and text, 720 units tall, y down) and `HudRenderer` (stb_easy_font text, one batched draw) |
| Aiming | `scripting/GameRuntime.h/.cpp`, `ScriptHost` | `ScriptPointer`: the mouse in HUD units and as a world ray; `input.mousePosition()`, `input.mouseRay()` |
| Scripts talking | `ScriptHost` | `other:send("takeDamage", 10)` calls a function on another entity's script; `other:has("rigidBody")` |
| Restart | `ScriptHost`, `game/main.cpp`, editor | `game.restart()`: the game reloads the scene, the editor stops and plays again |
| Bug fix | `ScriptHost` | An entity spawned while already touching something now gets its enter callback (found by playing) |
| The game | `assets/scripts/shooter/*.lua` | `player`, `bullet`, `enemy`, `debris`, `health_pack`, `director` |
| The level | `assets/scenes/arena.scene.json`, `tools/make_arena.py` | A walled arena with cover, spawn points, pickups and four waves |
| Hosts | `game/main.cpp`, `editor/` | Pass the pointer, draw the HUD, honor restarts; `game` and `editor` now open the arena |
| Tests | `scripting_tests.cpp`, `gpu_tests.cpp` | The spawn-contact regression; the arena played headless by an aim-bot; HUD pixels |

## Files that changed

```
native/
├── assets/scripts/shooter/        new: player, bullet, enemy, debris, health_pack, director (+ .meta)
├── assets/scenes/arena.scene.json new (+ .meta)
├── assets/shaders/hud.vert/.frag  new
├── tools/make_arena.py            new (reuses make_playground.py's helpers)
├── src/render/Hud.h/.cpp          new
├── src/scripting/                 ScriptPointer, hud / mouse / send / has / restart APIs, makePointer, spawn-contact fix
├── src/game/main.cpp              pointer, HUD, restart; opens the arena
├── src/editor/                    pointer + HUD in Play mode, restart, overlay moved; opens the arena
├── CMakeLists.txt                 + Hud.cpp
├── docs/phase-7.md, images/       new; README, ARCHITECTURE, phase-6.md updated
└── tests/scripting_tests.cpp, gpu_tests.cpp
```

## Build and run

```bash
cd native
cmake -S . -B build
cmake --build build -j          # Windows: cmake --build build --config Debug
./build/bin/game                # Windows: .\build\bin\Debug\game.exe
```

**WASD** move · **mouse** aim · **left click** (or Space) shoot · **Shift** faster · **Q / E** swing the camera · **R** restart · **Esc** quit.

Survive four waves:
- **Grunts** (red cubes): steady.
- **Runners** (orange spheres): fast and fragile.
- **Tanks** (big purple cubes): slow, they hit hard, and take 12 shots.

Green packs heal 30 and come back after 15 s. The editor (`./build/bin/editor`) opens the same arena; press F5 to play it in the viewport.

**Change the game without compiling.** Waves are data on the `Game` entity (Inspector → Script → Properties → waves). Enemy types are the `KINDS` table at the top of `director.lua`. Player speed, fire rate and damage are properties on `Player`. Save a script while the game runs and it hot-reloads.

## How it works

### 1. Who does what

```
Game (director.lua) ── spawns ──► Enemy (enemy.lua) ×N ── send("takeDamage") ──► Player (player.lua)
     ▲  listens: "enemyKilled", "playerDied"                       │ spawns
     │                                                               ▼
     └──────────── events.publish("enemyKilled") ◄── takeDamage ── Bullet (bullet.lua) ── debris.lua
                                                                   Health Pack (health_pack.lua) ── send("heal")
```

No script holds a list of the others:
- **Bullets** don't know what an enemy is. They call `send("takeDamage")` on whatever they touch: enemies answer `true`, and walls have no script, so the answer is `nil`.
- **Enemies** don't know about the score; they announce `enemyKilled`.
- **The director** doesn't know how enemies move; it spawns them and counts the announcements.

Any of these scripts can be swapped (a smarter enemy, a different weapon) without touching the others.

Two ways for scripts to talk, and when to use each:

| | `other:send("name", ...)` | `events.publish("name", data)` |
|---|---|---|
| Who receives | one specific entity | everyone who subscribed |
| Answer | the function's return value | none |
| Use for | "you, take 10 damage" | "an enemy died" (score, sound, achievements...) |

### 2. Aiming with the mouse

```
host program, every frame:  mouse pixel ──makePointer──► ScriptPointer { hud position, world ray }
player.lua, every step:     origin, dir = input.mouseRay()
                            t = (0.9 - origin.y) / dir.y        -- where the ray reaches chest height
                            aim = (origin + dir * t) - playerPosition, flattened
```

The engine only provides the ray. The script decides what to do with it, here intersecting it with a horizontal plane, which is two lines of algebra. The ray is built with the same `rayFromScreen` the editor uses for clicking (Phase 5), from the game camera. In the editor the mouse is measured inside the viewport image, so aiming works there too.

### 3. The HUD: immediate mode, again

Like ImGui in the editor, the HUD has no widget objects. Every step, scripts call `hud.rect(...)` and `hud.text(...)`; the canvas is cleared at the start of each step and drawn after the scene each frame.
- **The player** draws its health bar, crosshair and red "hurt" flash.
- **The director** draws the wave, score and the big messages.

They don't coordinate; they just draw. The canvas is 720 units tall whatever the window size, so the layout holds at any resolution. Text comes from `stb_easy_font`, a public-domain font made of rectangles: no font file, no texture, a few hundred triangles per frame in one draw call.

### 4. The director's state machine

```
intro ──2.5 s──► fighting(wave 1) ──queue empty and none alive──► breather ──3 s──► fighting(wave 2) ...
   any state ──"playerDied"──► lost            last wave cleared ──► won        won / lost ──R──► game.restart()
```

A wave is a queue of enemy kinds, spawned one every 0.6 s at a random corner. `alive` goes up on spawn and down on each `enemyKilled`. The waves themselves are plain data in the scene file, so a designer can rebalance the game in the inspector.

### 5. A bug only playing could find

The first real-input test fired for ten seconds into a crowd of enemies and scored 0. The headless test had passed, because its aim-bot shot from a distance. The problem was a bullet fired point-blank into an enemy:
1. The bullet was **spawned during the step**, and spawned entities only get their script instance at the start of the next step.
2. The physics step that same frame found the bullet already overlapping the enemy and reported it.
3. The contact tracker published "began", and the callback was dropped because the bullet had no script instance yet.
4. The next step the contact was no longer new, so it was never delivered.

The fix is in `ScriptHost::onContact`: if a contact involves an entity whose script hasn't started yet, start it there (`onStart`, then the callback). A regression test spawns a trigger on top of a target and checks the callback arrives after `onStart`.

Logging every bullet hit then confirmed the rest works. In a blind circular mouse sweep, 6 of 6 bullets that reached an enemy hurt it (`send` returned `true`); the others hit walls and crates (`nil`).

### 6. Balance, tested

`scripting_tests.cpp` plays the arena headless. An aim-bot that never moves holds the trigger and points the mouse ray straight down at an enemy each frame. The test checks:
- it clears at least wave 1 and scores;
- the HUD contains the score and health text;
- no script errors occur.

Standing still, it reaches wave 2 with 800 points and then is overrun, a decent sign that the game is beatable but not trivial.

## Exercises

1. **A second weapon.** Add a shotgun on the right mouse button: five bullets in a spread (rotate `self.aim` by −20°…20° around the Y axis), slower fire rate, shorter `life`. Show the current weapon on the HUD. Then make it a pickup that appears in wave 3.
2. **Smarter enemies.** Runners currently run straight at you and slide around pillars. Make them flank: aim for a point beside the player (perpendicular to the line between them), switching sides every few seconds. Or give tanks a charge: stop, flash for 0.5 s, then dash.
3. **Sound.** The plan put audio here as optional. Add miniaudio (single header, public domain) behind a tiny C++ `Audio` class with `play(path)`, expose `audio.play("sounds/shot.wav")` to scripts, and play sounds on shooting, hits, deaths and wave starts. Where should the call go so the death sound plays only once per enemy?

## Known limitations and what comes next

- **Blocky text.** `stb_easy_font` is readable but crude. A font atlas from `stb_truetype` would give smooth, any-size text (TODO in `render/Hud.h`).
- **No audio** (exercise 3).
- **Simple enemy AI**: straight-line chasing with physics sliding, no pathfinding. A navigation grid with A* would be the next step for levels with mazes.
- **Every shot spawns an entity** through the scene serializer: fine at a few hundred per minute, wasteful at thousands (TODO: object pools).
- **Physics limits from Phase 6** apply: bullets are fast enough that very thin walls could be skipped; walls here are 1 m thick.
- **Tested on Linux with Mesa only.** The Windows and macOS commands follow the same CMake flow but weren't run here.

## Where the engine stands

Seven phases, each built on the last:

```
core     window, input, fixed timestep, logging, math, geometry and rays
render   shaders, meshes, textures, camera, forward renderer, framebuffers, HUD
scene    ECS (sparse sets, generational ids), hierarchy, physics, collisions, events
assets   GUIDs in .meta files, OBJ / glTF import, caches, readable JSON scenes
editor   docked panels, gizmos, generated inspector, undo / redo, Play mode
scripting Lua 5.4 + sol2, hot reload, contained errors, one runtime for game and editor
game     the player program, and this shooter: a scene, six scripts, no game C++
```

Good next projects, each a phase of its own:
- shadows (a shadow map from the sun);
- audio;
- a font atlas;
- a navigation grid for AI;
- packaging a game: assets copied next to the executable, and the `XE_ASSET_DIR` development path turned off;
- swapping in Jolt Physics behind `PhysicsWorld::step`.
