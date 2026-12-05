# Xordor Engine (C++)

A small, Unreal-style game engine written in C++17 to learn how engines work. Every system is the simplest version that works, comments explain *why*, and each phase ends with exercises.

- **Design:** [ARCHITECTURE.md](ARCHITECTURE.md) (modules, main classes, how a frame flows from input to pixels)
- **Stack:** OpenGL 4.1 (Windows, macOS, Linux), GLFW, glad, GLM, stb, nlohmann/json, cgltf, Dear ImGui, Lua 5.4 with sol2, doctest
- **Sample game (Phase 7):** a small arena shooter

## Phases

| Phase | Topic | Status |
|---|---|---|
| 1 | Window, input, main loop (fixed and variable timesteps), logging, math | [Done](docs/phase-1.md) |
| 2 | Renderer: shaders, meshes, textures, camera, forward renderer with a directional light | [Done](docs/phase-2.md) |
| 3 | Scene graph and entity-component system: Transform, MeshRenderer, Camera, Light, Collider | [Done](docs/phase-3.md) |
| 4 | Assets: GUIDs, OBJ / glTF import, texture cache, scenes saved as JSON | [Done](docs/phase-4.md) |
| 5 | Editor: docking, viewport with gizmos, outliner, inspector, undo / redo | [Done](docs/phase-5.md) |
| 6 | Gameplay: Lua scripting, player controller, collisions, events | [Done](docs/phase-6.md) |
| 7 | Sample game: a playable shooter level | [Done](docs/phase-7.md) |

## Quick start

```bash
cd native
cmake -S . -B build          # first run downloads GLFW, GLM, stb, nlohmann/json, cgltf, Dear ImGui, Lua, sol2 and doctest with git
cmake --build build
ctest --test-dir build       # unit tests (add -DXE_GPU_TESTS=ON to the first line for the GPU tests)
./build/bin/game             # the arena shooter: WASD, mouse aim, click to shoot (Windows: .\build\bin\Debug\game.exe)
./build/bin/editor           # the editor, on the same arena; F5 plays it in the viewport
./build/bin/game scenes/playground.scene.json   # the Phase 6 playground
./build/bin/sandbox          # the scene running, loaded from assets/scenes/
./build/bin/render_demo      # Phase 2: the renderer on its own
./build/bin/timestep_demo    # Phase 1: the main loop
```

Per-platform prerequisites are in [docs/phase-1.md](docs/phase-1.md#build-and-run); editor controls are in [docs/phase-5.md](docs/phase-5.md#editor-controls), sandbox controls in [docs/phase-4.md](docs/phase-4.md#sandbox-controls).

## Layout

```
src/core/      engine basics: window, input, main loop, logging, math (Phase 1)
src/render/    shaders, meshes, textures, camera, forward renderer (Phase 2)
src/scene/     entities, components, hierarchy, collision queries, scene renderer (Phase 3)
src/assets/    asset ids and .meta files, model import, caches, JSON scenes (Phase 4)
src/editor/    the editor: panels, gizmos, undo / redo, Play (Phase 5, 6)
src/scripting/ Lua scripts (sol2 bindings) and the game runtime (Phase 6)
src/game/      the game player: runs a scene (Phase 6); the shooter is scripts + a scene (Phase 7)
src/sandbox/   demo apps that grow each phase
assets/        shaders, textures, models, scenes and Lua scripts, each with a .meta file
tests/         doctest unit tests and GPU tests
tools/         scripts that generate the sample textures and models
cmake/         build helpers and pinned dependencies
third_party/   generated OpenGL loader (glad)
docs/          one write-up per phase
```

All seven phases are done; [docs/phase-7.md](docs/phase-7.md#where-the-engine-stands) sums up the engine and suggests what to build next.
