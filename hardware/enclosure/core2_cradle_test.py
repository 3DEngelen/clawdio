"""Core2 cradle test piece: a sleeve with a back ledge and side windows.

Run in the build123d MCP session (execute_file) or with build123d installed.
Feature positions: .claude/skills/core2-enclosure/reference/core2-features.md
Prints back-down (largest face on the bed), no supports.
"""
from build123d import *

FLOOR = 2.0   # back ledge thickness; Core2 screen ends flush with the rim
CL = 0.25     # clearance per side
WALL = 3.0
POCK = 54 + 2 * CL
OUT = POCK + 2 * WALL
H = FLOOR + 16.5

outer = extrude(RectangleRounded(OUT, OUT, 5 + CL + WALL), H)
pocket = Pos(0, 0, FLOOR) * extrude(RectangleRounded(POCK, POCK, 5 + CL), 16.5)
back_opening = extrude(RectangleRounded(46, 46, 4), FLOOR)  # push-out, vents, rear mic
cradle = outer - pocket - back_opening


def wall_cut(face, a0, a1, z0, z1):
    """Window through one wall. a: coordinate along the face; z: Core2 frame (0 = back)."""
    length, height = a1 - a0, z1 - z0
    ac, zc = (a0 + a1) / 2, FLOOR + (z0 + z1) / 2
    depth = WALL + 2
    if face in ("-X", "+X"):
        s = -1 if face == "-X" else 1
        return Pos(s * (POCK / 2 + WALL / 2), ac, zc) * Box(depth, length, height)
    s = -1 if face == "-Y" else 1
    return Pos(ac, s * (POCK / 2 + WALL / 2), zc) * Box(length, depth, height)


cuts = [
    wall_cut("-X", -21.2, -7.8, 4.0, 12.5),   # Grove
    wall_cut("-X", -6.5, 6.5, 4.0, 12.5),     # USB-C, 13 x 8.5
    wall_cut("-X", 7.9, 17.4, 4.0, 12.5),     # power button
    wall_cut("-Y", -15.5, 0.5, 4.5, 12.5),    # microSD
    wall_cut("-Y", 2.8, 20.5, 3.0, 14.0),     # small holes + round recess (reset?)
    wall_cut("+Y", -17.0, 1.0, 2.5, 14.5),    # speaker grille
]
for c in cuts:
    cradle -= c

# 0.5 mm chamfer on the bed edge (elephant's foot), 0.6 mm lead-in on the pocket rim
bed_edges = [e for e in cradle.edges().filter_by_position(Axis.Z, -0.01, 0.01)
             if max(abs(e.center().X), abs(e.center().Y)) > OUT / 2 - 3.5]
cradle = chamfer(bed_edges, 0.5)
rim_edges = [e for e in cradle.edges().filter_by_position(Axis.Z, H - 0.01, H + 0.01)
             if max(abs(e.center().X), abs(e.center().Y)) < POCK / 2 + 0.5]
cradle = chamfer(rim_edges, 0.6)

show(cradle, "cradle")
