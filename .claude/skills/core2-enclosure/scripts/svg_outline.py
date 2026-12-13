"""Convert a single-path SVG outline into a centred point list for build123d.

Usage:  uv run --no-project python -I scripts/svg_outline.py <in.svg> <out.py> [width_mm]

Supports the path commands M L H V C Z (absolute and relative). Cubic curves are
sampled with 8 segments. SVG Y points down, so Y is flipped. The output is a
Python file defining OUTLINE = [(x, y), ...], centred on (0, 0) and scaled so
the outline's width is width_mm (default 1.0, i.e. multiply by the size you want).
"""
import re
import sys
import xml.etree.ElementTree as ET


def parse(d):
    toks = re.findall(r"[MLHVCZmlhvcz]|-?\d*\.?\d+(?:e-?\d+)?", d)
    pts, i, cmd, cur, start = [], 0, None, (0.0, 0.0), (0.0, 0.0)
    num = lambda: float(toks[i])  # noqa: E731
    while i < len(toks):
        if re.fullmatch(r"[A-Za-z]", toks[i]):
            cmd = toks[i]; i += 1
            if cmd in "Zz":
                cur = start
                continue
        rel = cmd.islower(); c = cmd.upper()
        ox, oy = cur if rel else (0.0, 0.0)
        if c in "ML":
            x, y = float(toks[i]) + ox, float(toks[i + 1]) + oy; i += 2
            if c == "M":
                start = (x, y); cmd = "l" if rel else "L"
            cur = (x, y); pts.append(cur)
        elif c == "H":
            cur = (float(toks[i]) + ox, cur[1]); i += 1; pts.append(cur)
        elif c == "V":
            cur = (cur[0], float(toks[i]) + oy); i += 1; pts.append(cur)
        elif c == "C":
            v = [float(t) for t in toks[i:i + 6]]; i += 6
            p0 = cur
            p1, p2, p3 = (v[0] + ox, v[1] + oy), (v[2] + ox, v[3] + oy), (v[4] + ox, v[5] + oy)
            for k in range(1, 9):
                t = k / 8; s = 1 - t
                pts.append(tuple(s**3 * p0[j] + 3 * s * s * t * p1[j] + 3 * s * t * t * p2[j] + t**3 * p3[j] for j in range(2)))
            cur = p3
        else:
            raise ValueError(f"unsupported path command {cmd!r}")
    return pts


def main():
    src, out = sys.argv[1], sys.argv[2]
    width = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
    paths = [e.get("d") for e in ET.parse(src).iter() if e.tag.endswith("path")]
    if len(paths) != 1:
        sys.exit(f"expected exactly one <path>, found {len(paths)}")
    pts = parse(paths[0])
    if pts[0] == pts[-1]:
        pts.pop()
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
    k = width / (max(xs) - min(xs))
    pts = [(round((x - cx) * k, 5), round(-(y - cy) * k, 5)) for x, y in pts]
    with open(out, "w", encoding="utf-8") as f:
        f.write(f"# {len(pts)} points, width {width}, from {src.replace(chr(92), '/').split('/')[-1]}\n")
        f.write("OUTLINE = [\n" + "".join(f"    {p},\n" for p in pts) + "]\n")
    print(f"wrote {len(pts)} points to {out}")


if __name__ == "__main__":
    main()
