#!/usr/bin/env python3
"""Writes assets/scenes/playground.scene.json, the Phase 6 demo level.

A level described in code is easy to review and to tweak, and the result is an
ordinary scene file: open it in the editor and change anything there.

    python3 tools/make_playground.py

Asset ids are read from the .meta files, so run the editor or game once first
if a new asset has no .meta yet.
"""

import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.normpath(os.path.join(HERE, "..", "assets"))

BUILTIN = {"cube": "00000000-0000-0000-0000-000000000001",
           "plane": "00000000-0000-0000-0000-000000000002",
           "sphere": "00000000-0000-0000-0000-000000000003"}


def ref(path):
    if path in BUILTIN:
        return {"id": BUILTIN[path], "path": "builtin:" + path}
    with open(os.path.join(ASSETS, path + ".meta")) as f:
        return {"id": json.load(f)["guid"], "path": path}


class Level:
    def __init__(self):
        self.entities = []

    def add(self, name, parent=None, position=(0, 0, 0), rotation=(0, 0, 0), scale=(1, 1, 1), **components):
        e = {"id": len(self.entities) + 1, "name": name}
        if parent:
            e["parent"] = parent
        e["transform"] = {"position": list(position), "rotation": list(rotation), "scale": list(scale)}
        e.update(components)
        self.entities.append(e)
        return e["id"]


def mesh(shape, color=(1, 1, 1), texture=None, specular=0.2, shininess=32, uv=(1, 1)):
    return {"mesh": ref(shape), "visible": True,
            "material": {"baseColor": list(color), "albedo": ref(texture) if texture else None,
                         "specular": specular, "shininess": shininess, "uvScale": list(uv)}}


def box(half=(0.5, 0.5, 0.5), center=(0, 0, 0), trigger=False):
    return {"shape": "box", "halfExtents": list(half), "radius": 0.5, "center": list(center), "isTrigger": trigger}


def sphere(radius=0.5, trigger=False):
    return {"shape": "sphere", "halfExtents": [0.5, 0.5, 0.5], "radius": radius, "center": [0, 0, 0], "isTrigger": trigger}


def script(path, **props):
    return {"script": ref(path), "properties": props}


def build():
    L = Level()
    L.add("Main Camera", position=(0, 4, 8), rotation=(-20, 0, 0),
          camera={"fovDegrees": 60, "near": 0.05, "far": 500, "primary": True},
          script=script("scripts/camera_follow.lua", target="Player", distance=7, height=3.5, turnSpeed=90, smoothing=0.15))
    L.add("Sun", rotation=(-50, 35, 0), light={"color": [1.0, 0.95, 0.88], "intensity": 1.0})

    # Ground: a 60 m plane whose 1 m box collider (scaled with it) sits just below the surface.
    L.add("Ground", scale=(60, 1, 60), meshRenderer=mesh("plane", texture="textures/checker.png", specular=0.05, uv=(7.5, 7.5)),
          collider=box(center=(0, -0.5, 0)))

    # The player: an unrotated physics box, with a visible child that turns.
    player = L.add("Player", position=(0, 1, 0), collider=box(half=(0.4, 0.8, 0.4)), rigidBody={"velocity": [0, 0, 0], "gravityScale": 1, "kinematic": False},
                   script=script("scripts/player.lua", speed=5, jumpSpeed=8.5, camera="Main Camera", spawn=[0, 2, 0], coins=10))
    model = L.add("Model", parent=player, scale=(0.8, 1.6, 0.8), meshRenderer=mesh("cube", color=(0.25, 0.5, 1.0), specular=0.5, shininess=48))
    L.add("Visor", parent=model, position=(0, 0.25, -0.5), scale=(0.7, 0.15, 0.1), meshRenderer=mesh("cube", color=(0.1, 0.1, 0.12), specular=0.9, shininess=96))

    # Steps up to a high coin, made of textured crates (static: no rigidBody).
    steps = L.add("Steps")
    for i, (x, h) in enumerate([(4, 0.5), (5.5, 1.0), (7, 1.5), (8.5, 2.0)]):
        L.add("Step " + str(i + 1), parent=steps, position=(x, h / 2, -3), scale=(1.5, h, 1.5),
              meshRenderer=mesh("cube", texture="textures/crate.png", specular=0.1, shininess=16), collider=box())

    # Barrels you can shove around (dynamic bodies).
    props = L.add("Barrels")
    for i, (x, z) in enumerate([(-3, -2), (-4, -1), (-3.5, 0.2)]):
        L.add("Barrel " + str(i + 1), parent=props, position=(x, 0, z), meshRenderer=mesh("models/barrel.obj", texture="textures/barrel.png", specular=0.2, shininess=24),
              collider=box(half=(0.38, 0.5, 0.38), center=(0, 0.5, 0)), rigidBody={"velocity": [0, 0, 0], "gravityScale": 1, "kinematic": False})
    L.add("Rock", position=(-6, 0.35, -6), rotation=(0, 30, 0), scale=(2, 2, 2),
          meshRenderer=mesh("models/rock.gltf", color=(0.33, 0.31, 0.28), specular=0.05, shininess=8), collider=box(half=(0.45, 0.25, 0.45)))

    # A sweeper that patrols across the middle and shoves the player (kinematic).
    L.add("Sweeper", position=(-5, 0.6, 3), scale=(1.2, 1.2, 1.2), meshRenderer=mesh("sphere", color=(0.9, 0.3, 0.2), specular=0.6, shininess=64),
          collider=sphere(0.5), rigidBody={"velocity": [0, 0, 0], "gravityScale": 0, "kinematic": True},
          script=script("scripts/patrol.lua", **{"from": [-5, 0.6, 3], "to": [5, 0.6, 3], "speed": 3}))

    # A windmill-ish spinner on a pole.
    L.add("Pole", position=(-7, 1.5, -1), scale=(0.3, 3, 0.3), meshRenderer=mesh("cube", color=(0.4, 0.4, 0.42)), collider=box())
    L.add("Blades", position=(-7, 3.2, -0.75), scale=(3, 0.3, 0.1), meshRenderer=mesh("cube", color=(0.9, 0.85, 0.7)),
          script=script("scripts/spinner.lua", axis=[0, 0, 1], degreesPerSecond=90))

    # Ten coins: flattened gold spheres with trigger colliders.
    coins = L.add("Coins")
    spots = [(2, 1, 2), (-2, 1, 3), (0, 1, -5), (-5, 1, -4), (3, 1, 5), (6, 1, 2), (-1, 1, 6), (-7, 1, 4)]
    for i, p in enumerate(spots):
        L.add("Coin " + str(i + 1), parent=coins, position=p, scale=(0.6, 0.6, 0.15),
              meshRenderer=mesh("sphere", color=(1.0, 0.78, 0.2), specular=0.9, shininess=64),
              collider=sphere(0.5, trigger=True), script=script("scripts/coin.lua", value=1, collector="Player", spin=120))
    L.add("Coin 9", parent=coins, position=(8.5, 3, -3), scale=(0.6, 0.6, 0.15),
          meshRenderer=mesh("sphere", color=(1.0, 0.78, 0.2), specular=0.9, shininess=64),
          collider=sphere(0.5, trigger=True), script=script("scripts/coin.lua", value=2, collector="Player", spin=200))
    return {"format": "xordor-scene", "version": 1,
            "environment": {"clearColor": [0.47, 0.62, 0.8], "skyAmbient": [0.2, 0.24, 0.32], "groundAmbient": [0.1, 0.09, 0.08]},
            "entities": L.entities}


def pretty(value, indent=0):
    """Like the engine's prettyJson: short arrays of plain values stay on one line."""
    pad, inner = " " * indent, " " * (indent + 2)
    if isinstance(value, dict) and value:
        items = [inner + json.dumps(k) + ": " + pretty(v, indent + 2) for k, v in value.items()]
        return "{\n" + ",\n".join(items) + "\n" + pad + "}"
    if isinstance(value, list) and value and any(isinstance(v, (dict, list)) for v in value):
        return "[\n" + ",\n".join(inner + pretty(v, indent + 2) for v in value) + "\n" + pad + "]"
    if isinstance(value, list):
        return "[" + ", ".join(json.dumps(float(v) if isinstance(v, (int, float)) and not isinstance(v, bool) else v) for v in value) + "]"
    if isinstance(value, float) or (isinstance(value, int) and not isinstance(value, bool)):
        return json.dumps(value)
    return json.dumps(value)


def main():
    path = os.path.join(ASSETS, "scenes", "playground.scene.json")
    with open(path, "w", newline="\n") as f:
        f.write(pretty(build()) + "\n")
    print("wrote", path)


if __name__ == "__main__":
    main()
