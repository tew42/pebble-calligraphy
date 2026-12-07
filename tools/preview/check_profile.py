#!/usr/bin/env python3
"""Check main.c's width profile against the profile as designed.

    python3 tools/preview/check_profile.py

The width along the stroke is specified in docs/stroke-design.md: a short swell
at the hour tip from HOUR_TIP_WIDTH to HOUR_BODY_WIDTH over the first
HOUR_SWELL_POSITION of the hour side, then

    w = MINUTE_TIP_WIDTH + (HOUR_BODY_WIDTH - MINUTE_TIP_WIDTH) (1 - u)^2

with u running 0 at the end of the swell to 1 at the minute tip. This evaluates
that specification in Python over all 720 minutes and requires main.c to agree
twice: its widths to within float32 rounding, and its drawing pixel for pixel
(the Python widths drawn through polygon.py and the firmware rasterizer must
give the framebuffer main.c gives).

When the profile in main.c changes on purpose, this file changes with it.
"""
from __future__ import annotations

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract
import polygon
import raster

#: float32 in the C against float64 here, over widths of order 6 px.
TOLERANCE_PX = 1e-4


def constants():
    source = open(extract.MAIN_C).read()
    out = {}
    for name in ("HOUR_TIP_WIDTH", "HOUR_BODY_WIDTH", "MINUTE_TIP_WIDTH",
                 "HOUR_SWELL_POSITION", "OUTLINE_WIDTH_COMPENSATION",
                 "VECTOR_EPSILON"):
        match = re.search(r"^#define[ \t]+" + name + r"[ \t]+([0-9.]+)f?\s*$",
                          source, re.MULTILINE)
        if not match:
            raise SystemExit(f"could not read #define {name} from main.c")
        out[name] = float(match.group(1))
    return out


def smooth_unit(p):
    p = min(1.0, max(0.0, p))
    return p * p * (3.0 - 2.0 * p)


def stroke_widths(arc, pivot, k):
    """The designed stroke width at each sample, from its arc length."""
    total = arc[-1]
    swell_end = k["HOUR_SWELL_POSITION"] * arc[pivot]
    span = total - swell_end
    widths = []
    for a in arc:
        if a <= swell_end:
            t = a / swell_end if swell_end > k["VECTOR_EPSILON"] else 1.0
            widths.append(k["HOUR_TIP_WIDTH"] + (k["HOUR_BODY_WIDTH"]
                          - k["HOUR_TIP_WIDTH"]) * smooth_unit(t))
        else:
            remaining = 1.0 - min(1.0, max(0.0, (a - swell_end) / span))
            widths.append(k["MINUTE_TIP_WIDTH"] + (k["HOUR_BODY_WIDTH"]
                          - k["MINUTE_TIP_WIDTH"]) * remaining * remaining)
    return widths


def main() -> int:
    k = constants()
    frames = raster.gather(times=[(h, m) for h in range(12) for m in range(60)])
    worst, worst_at, specs = 0.0, None, []
    for frame in frames:
        arc = [row[4] for row in frame["centerline"]]
        mine = [max(0.0, w - k["OUTLINE_WIDTH_COMPENSATION"])
                for w in stroke_widths(arc, frame["pivot"], k)]
        theirs = [row[3] for row in frame["centerline"]]
        for a, b in zip(mine, theirs):
            if abs(a - b) > worst:
                worst, worst_at = abs(a - b), (frame["hour"], frame["minute"])
        points = [(x, y) for x, y, *_ in frame["centerline"]]
        specs.append((polygon.polygon_from(points, mine,
                                           polygon.bisector_tangents(points)),
                      points[frame["pivot"]:]))
    identical = sum(a["buffer"] == b["buffer"] for a, b in
                    zip(raster.render_polygons(specs), frames))
    print(f"main.c width profile vs the design, {len(frames)} minutes")
    print(f"  worst width disagreement: {worst:.3e} px"
          + (f" at {worst_at[0] or 12:02d}:{worst_at[1]:02d}" if worst_at else ""))
    print(f"  pixel-identical frames:   {identical}/{len(frames)}")
    if worst > TOLERANCE_PX or identical != len(frames):
        print("FAIL: main.c does not draw the designed profile")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
