# Can Claude design a Claude-logo-shaped 3D-printed body for the Core2?

Researched 2026-12-13. Question: can we give Claude Code CAD abilities (skill, subagent or MCP server) so it can design a printable "robot body" that holds our M5Stack Core2 v1.3, like the MakerWorld "Codex quota robot", but shaped like the Claude spark? Our repo is the Core2 port of `cegware/clawdio`; see [ports/core2.md](ports/core2.md).

Labels: **[source]** read in the linked primary source. **[measured]** I downloaded an official file and measured it (nothing installed; parsed with the Python already in `daemon/.venv`). **[inference]** my reasoning. **[unverified]** not traced to a primary source. Nothing was installed or published.

## Answer in brief

- **Yes, and it needs no new subsystem.** Claude can already write code-CAD (build123d or OpenSCAD) and run it. What it lacks is a way to *see* the result. An MCP server that returns rendered images closes that loop: Claude Code shows PNG/JPEG images returned by an MCP tool inline to the model ([code.claude.com/docs/en/mcp, "Images in tool results"](https://code.claude.com/docs/en/mcp)).
- **Recommended:** add [`pzfreo/build123d-mcp`](https://github.com/pzfreo/build123d-mcp) at project scope (only needs `uv`, which this PC already has), plus a small project skill `.claude/skills/core2-enclosure/` that holds the Core2 dimensions, the official Core2 STL and the print rules. Fallback: OpenSCAD + [`RobertCoop/openscad-mcp`](https://github.com/RobertCoop/openscad-mcp) (direct 3MF export, but needs OpenSCAD installed). A subagent is optional.
- **Core2 geometry is official and free:** 54.0 x 54.0 x 16.5 mm, R5 corners, and an official STL in `m5stack/M5_Hardware` (MIT).
- **The logo is the hard part, legally and geometrically.** Anthropic publishes the spark as SVG (press kit, and in the Claude Platform docs), but its Trademark Guidelines say its marks may be used "only as specifically permitted by us and only in materials we approve beforehand" and forbid alterations "(changes to color, font, proportion, or otherwise)". There is no fan, personal-use or merchandise exception in that document. Geometrically, the spark's solid hub is only ~21% of its width, so a 54 mm Core2 cannot sit *inside* it at any printable size; it has to sit in front of a spark-shaped back plate.
- **The reference MakerWorld model could not be read**: MakerWorld returned HTTP 403 to automated fetches and search engines did not index it. Its dimensions, parts, print settings and license are **unverified**.

## 1. The reference model (MakerWorld 3294378)

| What | Finding | Source |
|---|---|---|
| Page fetch | `https://makerworld.com/en/models/3294378-...` returns **HTTP 403 Forbidden** to WebFetch. I did not try to work around it. | [source] fetch attempt 2026-12-13 |
| Search | Two web searches ("Codex quota robot" M5Stack makerworld; makerworld 3294378) did not return this model. They returned *other* quota gadgets, e.g. MakerWorld [3422571 "AI Usage Monitor – Claude & Codex Desktop Display"](https://makerworld.com/en/models/3422571) and [3017281 "AI leftovers"](https://makerworld.com/en/models/3017281-ai-leftovers). These are **not** the reference model. | search results |
| Description, size, parts, print settings | **Unverified.** From the title only: a robot-shaped printed body that holds an M5Stack Core as its face. | title in the URL |
| License / remix | **Unverified.** MakerWorld shows a license per model; open the page in a browser and read it before remixing or reusing any geometry. | [unverified] |

Precedent in this repo: the original C3 build already uses a MakerWorld enclosure ([README.md](../README.md) "Original C3 build", [makerworld 3124939](https://makerworld.com/pt/models/3124939-clawdio-your-claude-code-companion)) and credits a remixed holder by scross01 ([README.md](../README.md) "Credits").

**Recommendation:** design from scratch around the official Core2 geometry (section 2) rather than remixing 3294378. Then its license does not matter, and nobody has to read the page by hand.

## 2. Core2 v1.3 physical facts

From the [Core2 v1.3 docs page](https://docs.m5stack.com/en/core/Core2_v1.3) **[source]**:

| Item | Value |
|---|---|
| Product size | 54.0 x 54.0 x 16.5 mm; weight 58.8 g |
| Screen | 2.0" IPS, 320 x 240, capacitive touch (ILI9342C / ILI9342E) |
| Ports | USB Type-C x 1; GROVE (HY2.0-4P, I2C+I/O+UART) x 1; microSD slot |
| Buttons | Power button ("Single click the left power button: Power on"); reset button ("Single click the bottom reset button: Reset") |
| Audio, other | Built-in speaker (NS4168 amp); PDM microphone SPM1423 *on the rear expansion board*; vibration motor; green power LED |
| Battery | 3.7 V @ 500 mAh, built in |
| M-Bus | 30-pin M5-Bus pinout is documented; no mechanical drawing of it on the page |
| Magnets | **Not mentioned** on the docs page (so don't design around them) |

Official mechanical files **[source]**:

- **Dimension drawing (PDF):** [K010-V13_Core2_v1.3_model-size.pdf](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/1231/K010-V13_Core2_v1.3_model-size.pdf). It gives 54 x 54 x 16.5 mm and **R5** corner radius (unit mm). Other side views are drawn without dimensions. They show: one side face with the power button, a USB-C slot and the Grove socket; one side face with the speaker grille and the "M5" mark; one side face with the microSD slot and a small hole; and the back with four corner screws, a keyhole hanging slot, a round central feature and the "CORE2" label. **[measured/inference]**: I read the views off the drawing myself. Which face is left, right or bottom is not dimensioned, so take positions from the STL, not the drawing.
- **3D model:** [`Products/K010-V13_Core2_v1.3/Structures/Core2_v1.3.stl`](https://github.com/m5stack/M5_Hardware/tree/master/Products/K010-V13_Core2_v1.3/Structures) in [m5stack/M5_Hardware](https://github.com/m5stack/M5_Hardware) (repo license **MIT**; Structures folder last changed 2026-07-15). No STEP or DXF is linked for this product.
- **[measured]** The STL (binary, 26,304 triangles, header `K010-AWS-V13...CORE2_FOR_AWS_V1_3`) holds **several separate bodies laid out along X**. One of them is exactly 54.0 (Y) x 16.5 (Z) x 54.0 (X) mm, the unit. The others are smaller (11.8, 12.9, 24.0 and 53.2 mm wide in X). Use the 54 mm body as a "keep-out" and clearance-check model. Discard or inspect the rest.
- Schematics: [core](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/644/CORE2_V1.0_SCH.pdf), [expansion board](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/486/core2_v1.3_SCH_2025_11_14_09_40_33.pdf).

Design implications **[inference]**: pocket 54.0 mm + ~0.3–0.4 mm per side of clearance, with R5 + clearance corners. Leave the face open (touch screen and the three touch "buttons" below it). Leave the power-button side, the USB-C cut-out, and the speaker grille open. Leave access to the bottom reset button. Leave room for the rear mic (do not seal the back airtight). A friction or snap cradle is simplest. The four back corner screws could also be used to bolt the Core2 to a printed plate, but measure their thread and spacing from the STL or a caliper first: neither is documented.

### Reference cradle: the "S3底座" STLs (local files) **[measured]**

The user has a MakerWorld download, `S3底座_stls` ("S3 base"), in their Downloads folder (not committed: license unknown). There are two binary STLs, `obj_1_(未保存).stl` and `obj_2_(未保存).stl` ("未保存" = "unsaved"). I measured them with a small script (bounding box, signed volume, cross-sections at 10/50/90 % height) and rendered them. The files contain no link to model 3294378. "S3" most likely means the CoreS3, which has the same 54 x 54 mm footprint as the Core2.

| | obj_1 | obj_2 |
|---|---|---|
| Triangles | 3,568 | 3,568 (same profile) |
| Bounding box | 77.7 x 71.8 x **30.0** mm | 77.7 x 71.8 x **5.0** mm |
| Volume | 33.1 cm³ | 6.0 cm³ |
| Likely use | Sleeve around the whole device | Thin ring / test-fit piece |

The cross-section is the same at every height:

- **Opening 54.0 x 54.0 mm**, walls **3.0 mm**, outer frame 60.0 x 60.0 mm with rounded corners. That is the Core2/CoreS3 footprint with **zero clearance**: a tight press fit. For our own cradle, use 0.2–0.3 mm per side (see below).
- **Side clips:** one hook-shaped lug on each of the left and right sides, 5.0 mm thick, with a **3.85 mm slot** between hook and wall (outer width 77.7 mm in total).
- **Back tabs:** four tabs about 11.8 mm long on one edge (total depth 71.8 mm).
- The clips and tabs probably fasten this frame into a larger robot body that is **not** in the download.
- **No cut-outs:** the 30 mm sleeve has plain walls, so on a Core2 it would cover the side ports and buttons.

Use in this project **[inference]**: a proven pattern for the cradle (square frame, 3 mm walls, clips into a separate body). For the Claude version, the back plate gets matching slots, or we model our own cradle with the same layout plus cut-outs.

### Required cut-outs for the cradle

Any cradle (our own, or one modelled on the frame above) **must** have openings for:

- **USB-C port:** at least 12 x 7 mm for common plugs, plus a cable channel through or behind the back plate.
- **Power button** (left side) and **reset button** (bottom): openings large enough for a finger or a pin.
- Also recommended: the speaker grille, microSD slot and Grove port if used. Do not seal the back airtight (rear mic).

Take the exact positions from the official Core2 STL (above), not from the drawing, and check them with a test print of the cradle alone.

## 3. CAD tooling Claude can drive

How each kind plugs in (official Claude Code docs) **[source]**:

- **MCP server:** `claude mcp add [options] <name> -- <command> [args...]`. Scopes are `local` (default, stored in `~/.claude.json` under the project path), `project` (".mcp.json in project root", shared via git) and `user` ([code.claude.com/docs/en/mcp](https://code.claude.com/docs/en/mcp)). Images an MCP tool returns are shown to Claude inline. The original bytes are saved under the session's `tool-results` directory (that needs v2.1.283+) (same page, "Images in tool results").
- **Skill:** `.claude/skills/<skill-name>/SKILL.md`, frontmatter `name`, `description` (recommended), `allowed-tools`, `context: fork`, etc. Bundled files (reference docs, `scripts/`) sit next to it, and `${CLAUDE_SKILL_DIR}` points at the skill folder ([code.claude.com/docs/en/skills](https://code.claude.com/docs/en/skills)).
- **Subagent:** `.claude/agents/<name>.md` with `name`, `description`, `tools`, `model`, `mcpServers` (by name or inline), and `skills` (preloaded) ([code.claude.com/docs/en/sub-agents](https://code.claude.com/docs/en/sub-agents)).

This repo has no `.mcp.json`, `.claude/skills/` or `.claude/agents/` yet (only `.claude/worktrees`). **[ours]**

### Comparison

Stars, last push and license are from the GitHub API on 2026-12-13.

| Tool | What it is | Plugs in as | Windows | Install (PowerShell) | Maturity | Exports | Preview back to Claude |
|---|---|---|---|---|---|---|---|
| [build123d](https://github.com/build123d/build123d) | Python B-rep code-CAD on OpenCascade | Code Claude writes and runs | pip wheels; Python 3.12–3.15 per README | `uv pip install build123d` (in a venv) | 4.1k stars, pushed 2026-12-13, Apache-2.0, v0.14.0 (2026-12-04) | STEP, BREP, STL, **3MF (`Mesher`)**, glTF, OBJ, SVG, DXF; imports STEP, STL, **SVG**, DXF ([docs/how_to/import_export.rst](https://github.com/build123d/build123d/blob/main/docs/how_to/import_export.rst)) | Only via a viewer ([OCP viewer / vscode-ocp-cad-viewer](https://github.com/bernhard-42/vscode-ocp-cad-viewer), 427 stars) or an MCP server |
| [CadQuery](https://github.com/CadQuery/cadquery) | Python B-rep code-CAD on OpenCascade | Code | yes | `uv pip install cadquery` | 6.3k stars, pushed 2026-12-13, LGPL-style license text in its LICENSE file (GitHub shows "Other"), v2.8.0 (2026-06-20) | STEP, STL, **3MF**, AMF, SVG, DXF, VRML, glTF; imports DXF but **not SVG** ([docs](https://cadquery.readthedocs.io/en/latest/importexport.html)) | Viewer only |
| [OpenSCAD](https://github.com/openscad/openscad) | CSG mesh modeller, own language | Code + CLI | Installers; `winget install --id=OpenSCAD.OpenSCAD -e` ([downloads](https://openscad.org/downloads.html)) | winget | 10.9k stars, pushed 2026-12-12. Last *tagged* release is still 2021.01; dev snapshots are newer | stl, off, amf, **3mf**, dxf, svg, csg, **png**… ([CLI manual](https://en.wikibooks.org/wiki/OpenSCAD_User_Manual/Using_OpenSCAD_in_a_command_line_environment)); `import()` reads **SVG**, DXF, STL, OFF, 3MF ([import manual](https://en.wikibooks.org/wiki/OpenSCAD_User_Manual/Importing_Geometry)) | Yes, from the CLI alone: `openscad -o out.png --render --imgsize 1024,1024 --camera ... model.scad` |
| [pzfreo/build123d-mcp](https://github.com/pzfreo/build123d-mcp) | MCP server: incremental build123d session, render, measure, validate, export | MCP (stdio) | **CI runs on windows-latest** (with a Windows stdio smoke test) | `claude mcp add` with `uv tool run --python 3.12 build123d-mcp@latest` | 197 stars, pushed 2026-12-11, Apache-2.0, v0.3.92 (2026-12-11), on the official MCP Registry | STEP, STL, SVG, DXF (README). 3MF not listed (build123d itself can) | Yes: "Render PNG, SVG, and DXF previews", measure, `import_cad_file` |
| [RobertCoop/openscad-mcp](https://github.com/RobertCoop/openscad-mcp) | MCP server around OpenSCAD: render views/sections, measure, interference/clearance checks, printability | MCP (stdio) and also a Claude Code plugin | Yes (documents `where openscad.exe`, `OPENSCAD_PATH`) | `claude mcp add openscad --transport stdio -- uvx openscad-mcp` (README) plus OpenSCAD itself | 188 stars, pushed 2026-09-10, MIT, on PyPI | STL, **3MF**, AMF, OFF, DXF, SVG, PDF, CSG; multi-part 3MF with named objects | Yes: render with scale bar and bbox, section views, printability report; can measure an existing STL |
| [jhacksman/OpenSCAD-MCP-Server](https://github.com/jhacksman/OpenSCAD-MCP-Server) | Prompt → image → 3D pipeline ("Devin's attempt") | MCP | unverified | see README | 226 stars, pushed 2026-11-17, MIT | unverified | unverified. Less suited to exact-fit parts **[inference]** |
| [rishigundakaram/cadquery-mcp-server](https://github.com/rishigundakaram/cadquery-mcp-server) | CadQuery generate + verify | MCP | unverified | see README | 22 stars, **last push 2025-06-29**, no license | unverified | unverified. Looks inactive |
| [neka-nat/freecad-mcp](https://github.com/neka-nat/freecad-mcp) | Drives a running FreeCAD through an add-on | MCP + FreeCAD add-on | Yes (installation guide covers platforms) | Install FreeCAD, copy `addon/FreeCADMCP`, start the add-on's RPC server, configure `uvx freecad-mcp` | 3.7k stars, pushed 2026-11-29, MIT | Everything FreeCAD exports (STEP, STL, 3MF…) | Yes, screenshots (README "Tools") |
| [ahujasid/mcp-for-blender](https://github.com/ahujasid/mcp-for-blender) (formerly `blender-mcp`; the old name redirects) | Drives Blender through an add-on | MCP + Blender add-on | Yes: `winget install --id=astral-sh.uv -e` then `uvx mcp-for-blender setup` | `claude mcp add blender uvx mcp-for-blender` | 38.8k stars, pushed 2026-12-13, GPL-3.0 | Blender STL/3MF/OBJ | Yes (viewport screenshots; the README also describes opt-in telemetry that can include them) |
| Fusion 360 MCPs, e.g. [faust-machines/fusion360-mcp-server](https://github.com/faust-machines/fusion360-mcp-server), [AuraFriday/Fusion-360-MCP-Server](https://github.com/AuraFriday/Fusion-360-MCP-Server) | Community bridges into Autodesk Fusion via its add-in API | MCP + Fusion add-in | Fusion is Windows/macOS | per README | 160 / 131 stars; MIT / other; none official from Autodesk found | Fusion exports | varies, unverified |
| Onshape MCPs, e.g. [hedless/onshape-mcp](https://github.com/hedless/onshape-mcp), [ReshefElisha/jarvis-onshape-mcp](https://github.com/ReshefElisha/jarvis-onshape-mcp) | Onshape REST API (cloud) | MCP + Onshape API keys | Any | per README | 180 stars, no license / 178 stars, other | Onshape exports | varies, unverified |
| [DMontgomery40/bambu-printer-mcp](https://github.com/DMontgomery40/bambu-printer-mcp) | Bambu printers: STL manipulation, slicing via BambuStudio/Orca, LAN printing | MCP (npm) | unverified | see README | 444 stars, pushed 2026-12-12, GPL-2.0 | n/a (slices and prints) | n/a. Not needed for design; slicing by hand in Bambu Studio is simpler **[inference]** |

Notes **[inference]**:

- For an *exact-fit* enclosure, code-CAD (build123d / OpenSCAD) beats GUI bridges (FreeCAD, Blender, Fusion). The model is a text file in git, parameters such as clearance are variables, and rerunning it is deterministic. Blender is a mesh/art tool. It is great for a sculpted figure, weak for tolerances.
- FreeCAD, Blender and Fusion MCPs need the desktop app running with an add-on and a local socket server. That is more moving parts on Windows.
- Without any MCP server, OpenSCAD alone can still give Claude previews. A skill script runs `openscad -o preview.png --render ...`, and Claude opens the PNG with its Read tool. build123d needs a renderer for that. The MCP server provides one.

## 4. The Claude logo as geometry, and what Anthropic allows

### Official vector files **[source]**

- **Anthropic press kit:** the newsroom's "Media assets → Download press kit" link ([anthropic.com/news](https://www.anthropic.com/news)) goes to `https://www.anthropic.com/press-kit`. That redirects (307) to a 26 MB zip on `assets.claude.com`. The zip contains `Anthropic logos/Claude logos/3 Claude Spark/SVG/Claude Spark - Clay.svg` and `.../PNG/Claude Spark - Clay.png`, plus `4 Claude icon/SVG/ClaudeIcon-Rounded.svg` and `ClaudeIcon-Square.svg`, the Claude and Claude Code wordmarks, and Anthropic logos. I listed the zip contents only. The zip holds **no license or usage-terms file**, and the newsroom section states no terms.
- **Claude Platform docs:** the "Link your Claude organization" button page publishes `claude-logo.svg` (24 x 24 viewBox, one path, fill `#D97757`) ([link-button](https://platform.claude.com/docs/en/manage-claude/oauth-apps/linked-billing/link-button)). Its use is tied to Linked Billing: "Customer may use the names and marks that Anthropic provides for Linked Billing … solely to enable Users to establish and manage Links" ([Linked Billing Beta Terms §9](https://www.anthropic.com/legal/linked-billing-terms)). So it is a convenient vector to *study*, but that grant does not cover a print.
- **[measured]** That docs path is one closed polygon of 158 vertices (one small curve), spanning 24 x 24 units. Its innermost vertices lie only **~2.5 units from the centre (12,12)**, so the solid hub is ~5/24 ≈ **21 % of the overall width**. The rays are irregular in length and taper.

### Making it look like the Claude logo

Three ways to get the spark shape, best first **[inference]**:

1. **Import the official SVG** (`Claude Spark - Clay.svg` from the press kit, above) straight into the CAD code: build123d `import_svg` or OpenSCAD `import("spark.svg")` + `linear_extrude`. That gives the exact outline, which can be scaled and given a thickness, chamfer or rounded top. It is the most accurate option and is easy to change. Same trademark caveat as below: fine for a private print, don't publish it.
2. **Use an existing MakerWorld logo model as a visual reference.** Web searches (2026-12-13) found fan-made Claude-themed models: a **Claude sunburst coin** (parametric, embossed logo, NFC cavity) and a **Claude-logo extruder wheel** for A1-series printers. Most of the rest are Clawd mascot models (e.g. [2556712 "Claude Code Mascot"](https://makerworld.com/ru/models/2556712-claude-code-mascot-double-sided-expression-multi-p)), which use the mascot, not the logo. The search snippets did not say which model IDs belong to the coin and the wheel. Candidates from the results: [3038973](https://makerworld.com/en/models/3038973), [2886752](https://makerworld.com/models/2886752), [2827948](https://makerworld.com/models/2827948), [2864883](https://makerworld.com/models/2864883). **[unverified]**: MakerWorld blocks automated fetching, so open them in a browser. Caveats:
   - These are fan uploads, so they carry the same trademark issue as the official mark. At least one Claude listing bans sharing or redistributing the files *or prints*. Read each model's license before reusing anything.
   - A downloaded STL is a mesh. Changing it (thicker plate, cradle pocket) is much harder than changing an SVG outline. These models are mainly useful to see how others gave the spark depth (bevels, layered rays, two colours).
3. **Draw a generic starburst** (own parametric rays, not traced from Anthropic's SVG). This is the only version that is safe to publish. It looks similar but is not the mark.

No ready-made spark STL turned up on Printables, Thingiverse or Cults in a quick search either. The "Spark" logo models there belong to other brands.

### Trademark terms **[source]**

[Anthropic Trademark Guidelines](https://assets.claude.com/f7874b435aabdaee5f836e888b4439b9b56a934b.pdf), "Effective—Aug 1, 2024" (linked from [anthropic.com/legal](https://www.anthropic.com/legal)). They cover "our names, logos, brand elements, and anything we use to identify our goods and services". Verbatim:

- "You may only use our trademarks as specifically permitted by us and only in materials we approve beforehand. We may terminate permission to use our trademarks at any time."
- "We will supply an image (or images) of the trademark(s) for your use and specific requirements regarding size, pixels, spacing, and the like. No alterations of our trademarks (changes to color, font, proportion, or otherwise) are permitted."
- "You may not use our trademarks in a manner that implies Anthropic's sponsorship or endorsement, or a relationship or affiliation with Anthropic, except as we expressly authorize."
- "Inquiries/Press Releases: If you have an existing business relationship with Anthropic and want to use our trademarks in a press release, on your website, or in another context, please email `marketing@anthropic.com`."

What the guidelines do **not** say: they have **no** section on personal use, fan art, 3D prints, merchandise, or remixes. There is no explicit exception, and no explicit mention either. Reading them plainly **[inference, not legal advice]**: printing a spark-shaped body for your own desk is not addressed. *Publishing* it (e.g. on MakerWorld) means distributing the mark in a new form, and that is exactly the case the "only as specifically permitted … approved beforehand" and "no alterations … proportion, or otherwise" clauses cover. Thickening, extruding or cutting a pocket in the spark arguably alters it. Options: keep the logo version private; or publish a generic, clearly different starburst (own geometry, not traced from Anthropic's SVG) and keep the name free of "Claude"/"Anthropic". This repo already ships the Clawd mascot under cegware's credit, and that is a separate question.

## 5. Recommendation

### Simplest workable path

> **Status (2026-12-13): set up.** `.mcp.json` pins `build123d-mcp@0.3.92` (smoke test passed on this PC). The skill is in `.claude/skills/core2-enclosure/`, with the official Core2 unit STL cut down to the unit. The logo SVG and its point list are in the gitignored `hardware/enclosure/private/`. A test plate (200 mm spark, 8 mm thick) built as a valid solid. Server limits found in the source: file paths must be under the repo or temp, `execute` cannot `open()` files, and `import_cad_file` takes STEP/STL/3MF only (no SVG).

1. **Add `build123d-mcp` at project scope** (needs only `uv`, already on this PC at `~\.local\bin\uv`; CI-tested on Windows). It gives Claude an incremental build → render PNG → measure → export loop, with images it can see. PowerShell, from the repo root:

   ```powershell
   claude mcp add build123d --scope project --transport stdio -- uv tool run --python 3.12 build123d-mcp@latest
   uv tool run --python 3.12 build123d-mcp@latest --version   # smoke test from the README
   ```

   This writes `.mcp.json` in the repo root (the project scope). Restart Claude Code afterwards. The README's equivalent JSON is `{"mcpServers":{"build123d-mcp":{"command":"uv","args":["tool","run","--python","3.12","build123d-mcp@latest"]}}}`. Consider pinning a version instead of `@latest` for reproducibility.

2. **Add a project skill** `.claude/skills/core2-enclosure/` (commit it). Contents:
   - `SKILL.md`: when to use (designing printed parts for the Core2). It states the facts from section 2, the clearance and printability rules below, the loop (build one feature, render, measure, then export STEP + STL to `hardware/enclosure/`), and the trademark note from section 4.
   - `reference/Core2_v1.3.stl`: the official MIT STL (credit m5stack/M5_Hardware), or a script that extracts the 54 mm body from it, for `import_cad_file` and interference checks.
   - `reference/spark.svg`: **only** if you decide to use the logo privately. Otherwise use a parametric "starburst" generator (N tapered rays, random lengths) that the skill describes.

3. **Optional subagent** `.claude/agents/cad-designer.md` with `mcpServers: [build123d]` and `skills: [core2-enclosure]`. Use it to keep long CAD sessions (many images) out of the main context. Not needed to start.

4. **Fallback** if build123d-mcp misbehaves on Windows: `winget install --id=OpenSCAD.OpenSCAD -e`, then `claude mcp add openscad --scope project --transport stdio -- uvx openscad-mcp`. That route gives direct 3MF export, interference/clearance checks against the imported Core2 STL, and a printability report. OpenSCAD's `import("spark.svg")` + `linear_extrude` is the most direct path from a 2D logo to a solid.

### Design sketch **[inference]**

- **The Core2 can't sit inside the spark.** The 54 mm square has a 76 mm diagonal. Putting it inside the hub (≈21 % of width) would need a spark ≈ 360 mm across, too big for a typical Bambu bed. Bed size for your model is **[unverified]**: check your printer's spec, commonly about 256 mm for X1/P1/A1 and 180 mm for A1 mini. So: **spark-shaped back plate + front cradle.**
  - Back plate: spark outline scaled to ~170–220 mm, extruded 6–10 mm, optionally with a 1–2 mm chamfer or rounded top. At 200 mm (≈ 8.3 mm per SVG unit) the narrow ray tips are still several mm wide. Have Claude `measure` the minimum ray width and keep it ≥ 2 mm (5 nozzle widths at 0.4 mm).
  - Cradle: a 54.6 x 54.6 mm (0.3 mm/side) R5.3 pocket, ~10–12 mm deep, bonded or dovetailed onto the hub so the screen sits proud of the rays. Add a lip of 1–1.5 mm over the bezel edge, or friction-fit side walls. Leave the touch screen and the three on-screen buttons below it fully exposed.
  - Cut-outs: USB-C slot (≥ 12 x 7 mm for common plugs) with a channel through the back plate as the cable exit; power button and reset button access; speaker-grille window; Grove opening if used; a slot to push the Core2 out from behind.
  - Stand: a separate wedge or kickstand foot (10–15° tilt), keyed into the back plate. That makes 2–3 parts, each flat on the bed with no supports.
- **Print (Bambu, any PLA/PETG profile):** parts flat on their largest face, 0.2 mm layers, 3–4 walls, 15 % infill. Optional colour: the clay colour `#D97757` (used in Anthropic's SVG) as filament for the plate. Use AMS colour changes only if your printer has one. Test-print the cradle alone first (it is ~15 min) to tune the clearance, then print the plate.
- **Claude's check loop:** after each feature, render front + iso PNGs, `measure` bbox/wall thickness, and check that the imported Core2 STL does not intersect the cradle. Export **STEP + STL** at the end. 3MF comes from build123d's `Mesher` or from Bambu Studio itself.

### Open items

- Read MakerWorld 3294378 by hand if you still want its specifics or license (blocked to automation).
- Measure the Core2's back screw size and spacing, and its USB-C/button offsets, from the official STL before finalising cut-outs.
- Open the MakerWorld logo candidates (section 4) in a browser to confirm which is the coin and the extruder wheel, and check their licenses.
- Decide whether to reuse the S3 frame's clip layout (section 2) or model a fresh cradle with the USB-C and button cut-outs.
- Decide the logo question (private only vs. a generic starburst you can publish) before anything goes on MakerWorld.
