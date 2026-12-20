"""The render check's map: flat ground of one palette green on the west half, flat water of one palette blue
on the east half, and nothing else, so a picture's every other colour is a unit's.

The two indices are the palette's plain Windows green and blue, which the game's own textures seldom use.
The map is generated at run time into an instance's game folder under a name no archive has (the folder's
other names may link into the player's install)."""
import os
import struct
from pathlib import Path

import hpipack

NAME = "impure-render-check"
CELLS = 512                     # height cells a side, 16 world units each
WU = CELLS * 16
HALF = WU // 2                  # world x where the water starts
SEA, LAND, BED = 64, 80, 0      # heights: the water's surface, the ground, the sea bed
GREEN, BLUE = 2, 4              # palette indices
STARTS = ((2048, 3072), (2048, 5120))
MINI = 32


def tnt():
    attrs = b"".join(struct.pack("<BHB", h, 0xFFFF, 0) for h in (LAND, BED) for _ in range(CELLS // 2)) * CELLS
    tiles = (struct.pack("<H", 0) * (CELLS // 4) + struct.pack("<H", 1) * (CELLS // 4)) * (CELLS // 2)
    gfx = bytes([GREEN]) * 1024 + bytes([BLUE]) * 1024
    attr = 64 + len(tiles)
    tilegfx = attr + len(attrs)
    mini = tilegfx + len(gfx)                   # no feature names before it
    header = struct.pack("<16i", 0x2000, CELLS, CELLS, 64, attr, tilegfx, 2, 0, mini, SEA, mini, 1, 0, 0, 0, 0)
    return (header + tiles + attrs + gfx + struct.pack("<ii", MINI, MINI)
            + (bytes([GREEN]) * (MINI // 2) + bytes([BLUE]) * (MINI // 2)) * MINI)


def ota():
    starts = "".join(f"[special{i}]{{specialwhat=StartPos{i + 1};XPos={x};ZPos={z};}}"
                     for i, (x, z) in enumerate(STARTS))
    return (f"[GlobalHeader]{{missionname={NAME};missiondescription=Generated for the render check;"
            "planet=Green planet;lineofsight=0;mapping=1;tidalstrength=20;solarstrength=20;lavaworld=0;"
            "gravity=112;minwindspeed=2000;maxwindspeed=2000;numplayers=2;size=16 x 16;SCHEMACOUNT=1;"
            "[Schema 0]{Type=Network 1;aiprofile=DEFAULT;SurfaceMetal=10;MohoMetal=40;HumanMetal=1000;"
            "ComputerMetal=1000;HumanEnergy=1000;ComputerEnergy=1000;MeteorWeapon=;MeteorRadius=0;"
            f"MeteorDensity=0;MeteorDuration=0;MeteorInterval=0;[specials]{{{starts}}}}}}}").encode()


def install(gamedir):
    tree = {}
    hpipack.insert(tree, f"maps/{NAME}.tnt", tnt())
    hpipack.insert(tree, f"maps/{NAME}.ota", ota())
    path = Path(gamedir) / f"{NAME}.ufo"
    tmp = path.with_name(path.name + ".tmp")
    tmp.unlink(missing_ok=True)
    tmp.write_bytes(hpipack.build(tree, method=2))
    os.replace(tmp, path)           # replaces a name, never writes through one
