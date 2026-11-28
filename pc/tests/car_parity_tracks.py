#!/usr/bin/env python3
"""Generate identical regular/death-car tracks for PC and PS3 comparisons."""

import argparse
import json
from pathlib import Path
import zlib


def track(death_car, ramp):
    checkpoint = ("Platformer_EntityPacks_GameStuff_ExplodingCarCheckpoint" if death_car
                  else "Platformer_EntityPacks_GameStuff_CarCheckpoint")
    ground = "Platformer_EntityPacks_GroundResizeNoRotate"
    triangle = "Platformer_EntityPacks_TriangleGround"
    spawn = "Platformer_EntityPacks_SpawnPoint"
    label = "Platformer_EntityPacks_TutorialMessage"
    entities = [
        {"uid": 1, "entType": ground, "posX": 100, "posY": -4,
         "w": 280, "h": 8, "style": 1, "rx": 1, "ry": 0},
        {"uid": 2, "entType": spawn, "posX": 5, "posY": 0,
         "minScreenX": 0, "maxScreenX": 0, "minScreenY": 0,
         "maxScreenY": 0, "editRotateValue": 0},
        {"uid": 815, "entType": checkpoint, "posX": 10, "posY": 1.37,
         "minScreenX": -1, "maxScreenX": 6, "minScreenY": -1,
         "maxScreenY": 3, "editRotateValue": 0},
    ]
    if ramp:
        entities.append({"uid": 3, "entType": triangle, "posX": 50, "posY": 0,
                         "ax": -5, "ay": 0, "bx": 5, "by": 0,
                         "cx": 5, "cy": 5, "rotationx": 1, "rotationy": 0,
                         "style": 1})
    for i, x in enumerate(range(20, 201, 20)):
        screen = int(x // 39.0365)
        entities.append({"uid": 100 + i, "entType": label, "posX": x, "posY": 7,
                         "minScreenX": screen, "maxScreenX": screen,
                         "minScreenY": 0, "maxScreenY": 0, "editRotateValue": 0,
                         "editStretchValue": 0.125, "colourName": "creature_fill",
                         "noteText": str(x), "z": 98})
    return {
        "formatVersion": 2, "version": 1633, "bpm": 120,
        "transposeValue": 0, "scaleIndex": 0, "firstScreenX": 0,
        "firstScreenY": 0, "playerX": 5, "playerY": 0,
        "screenData": [{"screenX": x, "screenY": y, "colourSchemeID": 150}
                       for x in range(-1, 7) for y in range(-1, 4)],
        "entityTypesUsed": sorted({entity["entType"] for entity in entities}),
        "entitiesB": entities, "entities": [],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    args.directory.mkdir(parents=True, exist_ok=True)
    for ramp in (False, True):
        for death_car in (False, True):
            name = ("ramp" if ramp else "flat") + ("-death" if death_car else "-regular")
            data = json.dumps(track(death_car, ramp), separators=(",", ":")).encode()
            (args.directory / (name + ".ZSN")).write_bytes(zlib.compress(data))


if __name__ == "__main__":
    main()
