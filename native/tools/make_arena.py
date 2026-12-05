#!/usr/bin/env python3
"""Writes assets/scenes/arena.scene.json, the Phase 7 sample game: a walled
arena where enemies come in waves.

    python3 tools/make_arena.py

Uses the helpers from make_playground.py. Asset ids come from .meta files.
"""

import os

from make_playground import ASSETS, Level, box, mesh, pretty, script, sphere

SIZE = 15  # half the arena's width, meters


def build():
    L = Level()
    # A high camera behind the player, looking down at an angle: the whole
    # fight stays in view and the mouse aims on the floor.
    L.add("Main Camera", position=(0, 13, 9), rotation=(-55, 0, 0),
          camera={"fovDegrees": 55, "near": 0.1, "far": 300, "primary": True},
          script=script("scripts/camera_follow.lua", target="Player", distance=8, height=13, turnSpeed=90, smoothing=0.2))
    L.add("Sun", rotation=(-60, 30, 0), light={"color": [1.0, 0.95, 0.88], "intensity": 1.05})

    # The director runs the waves; the waves are plain data, easy to edit.
    L.add("Game", script=script("scripts/shooter/director.lua", waves=[
        {"grunt": 4},
        {"grunt": 4, "runner": 3},
        {"grunt": 5, "runner": 4, "tank": 1},
        {"grunt": 6, "runner": 6, "tank": 2},
    ]))

    # Floor and walls.
    L.add("Floor", scale=(SIZE * 2, 1, SIZE * 2), meshRenderer=mesh("plane", texture="textures/checker.png", specular=0.05, uv=(SIZE / 4, SIZE / 4)),
          collider=box(center=(0, -0.5, 0)))
    walls = L.add("Walls")
    wall_look = dict(color=(0.42, 0.45, 0.52), specular=0.1)
    for name, pos, scale in [("Wall North", (0, 1, -SIZE - 0.5), (SIZE * 2 + 2, 2, 1)),
                             ("Wall South", (0, 1, SIZE + 0.5), (SIZE * 2 + 2, 2, 1)),
                             ("Wall West", (-SIZE - 0.5, 1, 0), (1, 2, SIZE * 2)),
                             ("Wall East", (SIZE + 0.5, 1, 0), (1, 2, SIZE * 2))]:
        L.add(name, parent=walls, position=pos, scale=scale, meshRenderer=mesh("cube", **wall_look), collider=box())

    # Cover: four pillars and some crate clusters.
    cover = L.add("Cover")
    for i, (x, z) in enumerate([(-6, -6), (6, -6), (-6, 6), (6, 6)]):
        L.add("Pillar " + str(i + 1), parent=cover, position=(x, 1.5, z), scale=(1.4, 3, 1.4),
              meshRenderer=mesh("cube", color=(0.55, 0.55, 0.6), specular=0.2), collider=box())
    for i, (x, z, h) in enumerate([(-10, 0, 1), (-9, 1, 1), (10, -1, 1), (10, 0, 2), (0, -10, 1), (1, -10, 1), (0, 10, 1)]):
        L.add("Crate " + str(i + 1), parent=cover, position=(x, h / 2, z), scale=(1, h, 1),
              meshRenderer=mesh("cube", texture="textures/crate.png", specular=0.1, shininess=16), collider=box())
    for i, (x, z) in enumerate([(-3, 9), (3, -9)]):
        L.add("Barrel " + str(i + 1), parent=cover, position=(x, 0, z),
              meshRenderer=mesh("models/barrel.obj", texture="textures/barrel.png", specular=0.2, shininess=24),
              collider=box(half=(0.38, 0.5, 0.38), center=(0, 0.5, 0)), rigidBody={"velocity": [0, 0, 0], "gravityScale": 1, "kinematic": False})

    # Where enemies appear: just inside each corner.
    spawns = L.add("Spawn Points")
    c = SIZE - 2
    for i, (x, z) in enumerate([(-c, -c), (c, -c), (-c, c), (c, c)]):
        L.add("Spawn " + str(i + 1), parent=spawns, position=(x, 0, z))

    # Health packs.
    packs = L.add("Pickups")
    for i, (x, z) in enumerate([(-11, -11), (11, 11)]):
        L.add("Health Pack", parent=packs, position=(x, 0.6, z), scale=(0.6, 0.6, 0.6),
              meshRenderer=mesh("cube", color=(0.3, 0.95, 0.4), specular=0.6, shininess=48),
              collider=box(trigger=True), script=script("scripts/shooter/health_pack.lua", amount=30, respawn=15))

    # The player, with a model that turns to aim and a gun on its front.
    player = L.add("Player", position=(0, 0.8, 0), collider=box(half=(0.4, 0.8, 0.4)),
                   rigidBody={"velocity": [0, 0, 0], "gravityScale": 1, "kinematic": False},
                   script=script("scripts/shooter/player.lua", health=100, speed=6, fireRate=7, bulletSpeed=24, damage=1,
                                 camera="Main Camera"))
    model = L.add("Model", parent=player, scale=(0.8, 1.6, 0.8), meshRenderer=mesh("cube", color=(0.25, 0.5, 1.0), specular=0.5, shininess=48))
    L.add("Gun", parent=model, position=(0, 0.06, -0.75), scale=(0.25, 0.08, 0.6), meshRenderer=mesh("cube", color=(0.15, 0.15, 0.17), specular=0.8, shininess=96))
    return {"format": "xordor-scene", "version": 1,
            "environment": {"clearColor": [0.16, 0.18, 0.24], "skyAmbient": [0.22, 0.25, 0.33], "groundAmbient": [0.1, 0.09, 0.08]},
            "entities": L.entities}


def main():
    path = os.path.join(ASSETS, "scenes", "arena.scene.json")
    with open(path, "w", newline="\n") as f:
        f.write(pretty(build()) + "\n")
    print("wrote", path)


if __name__ == "__main__":
    main()
