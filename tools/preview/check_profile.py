#!/usr/bin/env python3
"""Check main.c's stroke against the stroke as designed: sampling and width.

    python3 tools/preview/check_profile.py

docs/stroke-design.md specifies:

- Width (section 5): the hour tip is HOUR_TIP_RATIO of the stroke weight (the
  body); over the first HOUR_SWELL_RATIO * body of arc it swells to the body
  (smoothstep), then

      w = tip + (body - tip) (1 - u)^2

  with u running 0 at the end of the swell to 1 where the release starts.
  Over the release, the last MINUTE_RELEASE_RATIO * tip of arc,
  a smoothstep closes the width to a point; a 1 px minute tip has none.
- Sampling (section 6): the swell in ceil(swell / MINIMUM_SAMPLE_SPACING)
  equal segments, one segment for the rest of the hour stem, the connector in
  ceil(sqrt(CONNECTOR_ERROR_COEFFICIENT * R / EDGE_TOLERANCE)) segments, the
  minute stem in one up to the release, the release like the swell.
- Rounding (section 6): outline vertices halfway between two pixels go to the
  one nearer their centerline sample.

This evaluates that specification in Python over all 720 minutes on emery and
gabbro at their default settings, again with the minute tip at 3 and 5 px so
the release is exercised, and at the corners of each watch's settings range
(weight, minute tip and both hand lengths all at their maximum, then all at
their minimum), and requires main.c to agree: the sample count and the swell spacing
exactly, the widths to within float32 rounding, and the drawing pixel for
pixel (the Python widths, offset and rounded through polygon.py and drawn by
the firmware rasterizer, must give the framebuffer main.c gives).

When the design in main.c changes on purpose, this file changes with it.
"""
from __future__ import annotations

import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract
import polygon
import raster

#: float32 in the C against float64 here, over widths of order 6 px.
TOLERANCE_PX = 1e-4

#: A coordinate this close to the edge of the outline's tie band (within
#: polygon.TIE_TOLERANCE of .5) may round either way between float32 and
#: float64, so there the C's own rounding is taken, and counted.
TIE_EDGE_MARGIN = 1e-5

NAMES = ("MINUTE_TIP_HALF_PX_DEFAULT", "HOUR_TIP_RATIO",
         "HOUR_SWELL_RATIO", "MINUTE_RELEASE_RATIO",
         "OUTLINE_WIDTH_COMPENSATION", "VECTOR_EPSILON",
         "EDGE_TOLERANCE", "MINIMUM_SAMPLE_SPACING",
         "CONNECTOR_ERROR_COEFFICIENT", "CONNECTOR_SEGMENTS_MIN",
         "CONNECTOR_SEGMENTS_MAX", "STEM_DENSE_SEGMENTS_MAX")


def number(text, name):
    text = text.replace("f", "")
    if not re.fullmatch(r"[0-9.()/ ]+", text):
        raise SystemExit(f"#define {name} is not a plain number: {text}")
    return float(eval(text))


def constants():
    """The #defines, each a number or a parenthesised ratio of two, plus each
    watch's default stroke weight from the per-watch #if block."""
    source = open(extract.MAIN_C).read()
    block = re.search(r"#if defined\(PBL_PLATFORM_GABBRO\)\n(.*?)#else\n(.*?)#endif",
                      source, re.S)
    if not block:
        raise SystemExit("could not find the per-watch settings block in main.c")
    out = {}
    for board, text in (("GABBRO", block.group(1)), ("EMERY", block.group(2))):
        match = re.search(r"#define STROKE_WEIGHT_DEFAULT (\S+)", text)
        out["STROKE_WEIGHT_DEFAULT_" + board] = number(match.group(1), "STROKE_WEIGHT_DEFAULT")
    for name in NAMES:
        match = re.search(r"^#define[ \t]+" + name + r"[ \t]+(.+?)\s*$",
                          source, re.MULTILINE)
        if not match:
            raise SystemExit(f"could not read #define {name} from main.c")
        out[name] = number(match.group(1), name)
    return out


def smooth_unit(p):
    p = min(1.0, max(0.0, p))
    return p * p * (3.0 - 2.0 * p)


def for_board(k, board):
    """The design constants as one watch sees them: its default stroke weight
    and the minute tip in pixels."""
    k = dict(k)
    k["HOUR_BODY_WIDTH"] = k["STROKE_WEIGHT_DEFAULT_" + board.upper()]
    k["MINUTE_TIP_WIDTH"] = 0.5 * k["MINUTE_TIP_HALF_PX_DEFAULT"]
    return k


def release_length(k):
    t = k["MINUTE_TIP_WIDTH"]
    if t > k["OUTLINE_WIDTH_COMPENSATION"] + k["VECTOR_EPSILON"]:
        return k["MINUTE_RELEASE_RATIO"] * t
    return 0.0


def stroke_widths(arc, k):
    """The designed stroke width at each sample, from its arc length."""
    total = arc[-1]
    body = k["HOUR_BODY_WIDTH"]
    t = k["MINUTE_TIP_WIDTH"]
    swell_end = min(k["HOUR_SWELL_RATIO"] * body, total)
    release_start = max(total - release_length(k), swell_end)
    tip = k["HOUR_TIP_RATIO"] * body
    widths = []
    for a in arc:
        if a <= swell_end:
            s = a / swell_end if swell_end > k["VECTOR_EPSILON"] else 1.0
            widths.append(tip + (body - tip) * smooth_unit(s))
        elif a > release_start and total - release_start > k["VECTOR_EPSILON"]:
            s = (a - release_start) / (total - release_start)
            widths.append(t + (k["OUTLINE_WIDTH_COMPENSATION"] - t)
                          * smooth_unit(s))
        else:
            span = release_start - swell_end
            remaining = (1.0 - min(1.0, max(0.0, (a - swell_end) / span))
                         if span > k["VECTOR_EPSILON"] else 0.0)
            widths.append(t + (body - t) * remaining * remaining)
    return widths


def segment_counts(radius, k):
    swell = k["HOUR_SWELL_RATIO"] * k["HOUR_BODY_WIDTH"]
    swell_segments = min(max(1, math.ceil(swell / k["MINIMUM_SAMPLE_SPACING"])),
                         int(k["STEM_DENSE_SEGMENTS_MAX"]))
    connector = math.ceil(math.sqrt(k["CONNECTOR_ERROR_COEFFICIENT"] * radius
                                    / k["EDGE_TOLERANCE"]))
    connector = min(max(connector, int(k["CONNECTOR_SEGMENTS_MIN"])),
                    int(k["CONNECTOR_SEGMENTS_MAX"]))
    release = release_length(k)
    release_segments = (min(max(1, math.ceil(release
                                             / k["MINIMUM_SAMPLE_SPACING"])),
                            int(k["STEM_DENSE_SEGMENTS_MAX"]))
                        if release > 0 else 0)
    return swell, swell_segments, connector, release, release_segments


def check_board(board, k, overrides=None):
    width, height = raster.BOARDS[board][1:]
    radius = min(width, height) / 2.0
    swell, swell_segments, connector, release, release_segments = \
        segment_counts(radius, k)
    expected_points = (1 + swell_segments + 1 + connector + 1
                       + release_segments)
    frames = raster.gather(times=[(h, m) for h in range(12) for m in range(60)],
                           board=board, overrides=overrides)
    worst, worst_at, specs = 0.0, None, []
    bad_count = bad_spacing = tie_edges = 0
    for frame in frames:
        arc = [row[4] for row in frame["centerline"]]
        if len(arc) != expected_points:
            bad_count += 1
        spacing = swell / swell_segments
        if any(abs(arc[i] - i * spacing) > 1e-3
               for i in range(swell_segments + 1)):
            bad_spacing += 1
        if release_segments and any(
                abs(arc[-1 - i] - (arc[-1] - i * release / release_segments))
                > 1e-3 for i in range(release_segments + 1)):
            bad_spacing += 1
        mine = [max(0.0, w - k["OUTLINE_WIDTH_COMPENSATION"])
                for w in stroke_widths(arc, k)]
        theirs = [row[3] for row in frame["centerline"]]
        for a, b in zip(mine, theirs):
            if abs(a - b) > worst:
                worst, worst_at = abs(a - b), (frame["hour"], frame["minute"])
        points = [(x, y) for x, y, *_ in frame["centerline"]]
        outline = polygon.polygon_from(points, mine,
                                       polygon.bisector_tangents(points))
        rounded = polygon.rounded_toward(outline, points)
        for i, ((x, y), c) in enumerate(zip(outline, frame["polygon"])):
            near = [abs(abs(v - round(v)) - 0.5) for v in (x, y)]
            if any(abs(d - polygon.TIE_TOLERANCE) < TIE_EDGE_MARGIN for d in near):
                tie_edges += 1
                rounded[i] = (float(c[0]), float(c[1]))
        specs.append((rounded, points[frame["pivot"]:]))
    identical = sum(a["buffer"] == b["buffer"] for a, b in
                    zip(raster.render_polygons(specs, board=board), frames))
    print(f"{board} (R {radius:g}), minute tip {k['MINUTE_TIP_WIDTH']:g} px: "
          f"{len(frames)} minutes")
    print(f"  samples: swell {swell_segments}, connector {connector}, "
          f"release {release_segments}, {expected_points} in all; wrong count "
          f"on {bad_count}, wrong swell or release spacing on {bad_spacing}")
    print(f"  worst width disagreement: {worst:.3e} px"
          + (f" at {worst_at[0] or 12:02d}:{worst_at[1]:02d}" if worst_at else ""))
    print(f"  pixel-identical frames:   {identical}/{len(frames)}"
          + (f" ({tie_edges} vertices at the tie band's edge taken from the C)"
             if tie_edges else ""))
    return (bad_count == 0 and bad_spacing == 0 and worst <= TOLERANCE_PX
            and identical == len(frames))


def main() -> int:
    k = constants()
    print("main.c's stroke against the design")
    results = [check_board(board, for_board(k, board))
               for board in ("emery", "gabbro")]
    for half_px in (6, 10):
        varied = for_board(dict(k, MINUTE_TIP_HALF_PX_DEFAULT=half_px), "emery")
        results.append(check_board("emery", varied,
                                   {"MINUTE_TIP_HALF_PX_DEFAULT": str(half_px)}))
    for board, weight, half_px, minute, hour in (
            ("emery", 15, 10, 95, 80), ("emery", 5, 2, 80, 60),
            ("gabbro", 20, 12, 95, 80), ("gabbro", 6, 2, 80, 60)):
        varied = for_board(dict(k, **{"STROKE_WEIGHT_DEFAULT_" + board.upper(): weight,
                                      "MINUTE_TIP_HALF_PX_DEFAULT": half_px}),
                           board)
        print(f"  (corner: weight {weight}, minute hand {minute}%, "
              f"hour hand {hour}% of it)")
        results.append(check_board(board, varied, {
            "STROKE_WEIGHT_DEFAULT": str(weight),
            "MINUTE_TIP_HALF_PX_DEFAULT": str(half_px),
            "MINUTE_LENGTH_PERCENT_DEFAULT": str(minute),
            "HOUR_LENGTH_PERCENT_DEFAULT": str(hour)}))
    ok = all(results)
    if not ok:
        print("FAIL: main.c does not draw the designed stroke")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
