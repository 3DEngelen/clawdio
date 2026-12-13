---
name: core2-enclosure
description: Design 3D-printable parts for the M5Stack Core2 (cradles, enclosures, stands, the Claude-logo body) with the build123d MCP server. Use when modelling, rendering, checking or exporting a printed part.
---

# Core2 enclosure design

Model with the `build123d` MCP server (`.mcp.json`). Work in a **tight loop**: one feature per `execute`, then `render_view` + `measure`, then the next feature. Look at every render before moving on.

Background, sources and tool choice: [docs/research-cad-claude-logo-enclosure.md](../../../docs/research-cad-claude-logo-enclosure.md).

## Server gotchas

- File paths must sit under the repo root (the server's working directory) or the temp folder. Use repo-relative paths.
- Inside `execute`, `open()`/`os` are blocked. To use data from a file, Read it yourself and paste the values into the code.
- `import_cad_file` reads STEP, STL and 3MF only. SVG outlines go through `scripts/svg_outline.py` (below).

## The Core2 (keep-out body)

- 54.0 x 54.0 x 16.5 mm, R5 corners ([official drawing](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1231/K010-V13_Core2_v1.3_model-size.pdf)).
- `reference/core2_v1.3_unit.stl`: the official M5Stack model (MIT, `reference/LICENSE-M5Stack.txt`), cut down to the unit, centred in X/Y, base at Z = 0. Load it with `import_cad_file(".claude/skills/core2-enclosure/reference/core2_v1.3_unit.stl", "core2")`.
- Port and button positions are not yet recorded. If `reference/core2-features.md` is missing, create it first: import the STL, render all six sides, and record which face is the screen, and the centre and size of the USB-C port, power button, reset button, speaker grille, microSD slot and Grove port, in the STL's coordinates. Every later design reads that file.

## Cradle rules

- Pocket: 54 mm + **0.25 mm per side** (54.5 x 54.5 mm), corners R5.25. Walls 3 mm.
- Required cut-outs: **USB-C** (at least 12 x 7 mm, plus a cable channel out the back), **power button**, **reset button**. Also: speaker grille, microSD and Grove if used, and a push-out hole in the back. Leave the rear vented (microphone on the back board).
- Leave the screen and the touch-button strip under it fully exposed.
- A proven layout to borrow: a square sleeve (3 mm walls) that clips into the body with side hooks and back tabs. The measurements are in the research doc, section 2.

## The Claude logo

The spark is an Anthropic trademark. All logo-derived files live in `hardware/enclosure/private/` (gitignored): the source SVG `claude-spark.svg` and the point list `spark_outline.py`. Designs that use the logo are for a **private** print. Export them into `private/`, and keep them out of commits, PRs and MakerWorld. A design meant for publishing uses a generic starburst drawn from your own parameters instead.

- Make or refresh the point list: `uv run --no-project python -I .claude/skills/core2-enclosure/scripts/svg_outline.py hardware/enclosure/private/claude-spark.svg hardware/enclosure/private/spark_outline.py`
- `OUTLINE` is centred and 1.0 wide. Read the file, paste the list into `execute`, scale it (e.g. `[(x*200, y*200) for x, y in OUTLINE]`), then `extrude(Polygon(*pts, align=None), thickness)`.
- At 200 mm the solid centre has an inner radius of about 21 mm, smaller than the Core2. So the shape is a spark back plate (170–220 mm, 6–10 mm thick) with the cradle on the front over the centre. Keep every ray at least 2 mm wide where it is narrowest.

## Print rules (Bambu, PLA/PETG)

- Each part prints flat on its largest face without supports. Bed size: ask the user for their printer model.
- At least 2 mm walls for structure, 0.25 mm clearance on sliding fits, 45° maximum overhang, chamfers instead of fillets on edges that touch the bed.
- For a new fit, export a small test piece (the cradle alone) before the full part.

## Done when

- `measure` shows a single valid solid per part, and every cut-out above is visible in a render that you looked at.
- `clearance(core2, cradle)` is at least 0.2 mm on all sides, and the Core2 sits flush with its screen exposed.
- STEP + STL exported per part to `hardware/enclosure/` (or `hardware/enclosure/private/` for logo designs), with a final front + iso render shown to the user.
