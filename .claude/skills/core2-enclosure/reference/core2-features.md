# Core2 v1.3 feature positions

Measured from `core2_v1.3_unit.stl` (2026-12-13). The STL imports as one triangulated face, so `render_view` shows nothing. These values come from depth maps of the mesh (depth inward from each outer face, 0.25 mm grid). Treat them as ±0.3 mm.

All coordinates are in the STL frame: X/Y centred (body spans ±27), Z = 0 at the back, Z = 16.5 at the screen.

## Orientation

| Face | What is there |
|---|---|
| +Z | Screen face. Glass/LCD are not in the cut unit. The bezel is about 3 mm on the sides. The touch-button strip is at the **-Y** edge. |
| -Z (z = 0) | Back: four corner screws at about (±22.5, ±22.5), a keyhole slot at x ≈ 11–17 running along Y, and a round feature at about (-1, 19) (mic port? unconfirmed). |
| -X | "Left" side, seen from the front: Grove, USB-C, power button. |
| +X | Plain. |
| +Y | "Top" side: speaker grille. |
| -Y | "Bottom" side: microSD, round recess, two small holes. |

## Features (min–max extents)

| Feature | Face | Along face | Z | Notes |
|---|---|---|---|---|
| Grove (HY2.0-4P) | -X | y -20.6 … -8.4 | 5.1 … 10.9 | deep opening |
| USB-C | -X | y -5.6 … 5.9 | 6.1 … 10.9 | recess around the port; centre y 0.1, z 8.5 |
| Power button | -X | y 8.4 … 16.4 | 4.1 … 11.6 | gap around the button cap; shallow relief up to y 17.9, z 13.9 |
| Green LED (?) | -X | y 9.9 … 15.9 | 3.1 … 4.9 | slot under the power button |
| Speaker grille | +Y | x -16 … 0 | 2.8 … 14.3 | shallow recessed panel with holes |
| microSD slot | -Y | x -12.6 … -0.6 | 7.1 … 9.1 | inside a shallow oval x -14.9 … -0.1, z 5.1 … 11.9 |
| Round recess (reset button?) | -Y | x ≈ 12 … 18.5 | ≈ 6.5 … 12.5 | shallow; wider relief x 10.1 … 19.9, z 5.1 … 13.9 |
| Two small holes (reset pin / mic?) | -Y | x 3.4 … 8.9 | 3.4 … 5.9 | |

Unconfirmed: which of the round recess and the small holes is the reset button. Cradles leave both open until a test print settles it.
