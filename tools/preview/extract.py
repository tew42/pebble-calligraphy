#!/usr/bin/env python3
"""Compile the geometry half of src/c/main.c on the host.

Everything in this directory that needs the watchface's own numbers gets them
here: the source is cut at the geometry cache, the `#include <pebble.h>` is
dropped, and the rest is compiled with a small stub for the Pebble types and a
driver that prints what was built. Nothing is re-derived in Python, so what is
measured is what the watch computes.

`raster.py` reuses `build()` with its own stub and driver, linking the same
extraction against the firmware's rasterizer instead of fake types. `gather()`
below is the lighter vector path: it reports the centerline and the integer
polygon without drawing anything, using libm for the trigonometry.

Needs a C compiler.
"""
from __future__ import annotations

import os
import re
import subprocess
import tempfile

MAIN_C = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "..", "..", "src", "c", "main.c")

TIMES = ((12, 0), (12, 1), (12, 2), (12, 3), (12, 4),
         (12, 5), (12, 7), (12, 12), (3, 0), (10, 10))

STUB = r"""
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define TRIG_MAX_ANGLE 0x10000
#define TRIG_MAX_RATIO 0xffff
typedef struct { int16_t x, y; } GPointStorage;
#define GPoint(a, b) ((GPointStorage){ (int16_t)(a), (int16_t)(b) })
typedef GPointStorage GPoint;
typedef struct { int16_t w, h; } GSize;
typedef struct { GPointStorage origin; GSize size; } GRect;
typedef struct Layer Layer;
typedef struct Window Window;
typedef struct GPath GPath;
typedef struct { uint32_t num_points; GPoint *points; } GPathInfo;
static int32_t sin_lookup(int32_t a) {
  return (int32_t)(sin((double)a * 2.0 * M_PI / TRIG_MAX_ANGLE)
                   * TRIG_MAX_RATIO);
}
static int32_t cos_lookup(int32_t a) {
  return (int32_t)(cos((double)a * 2.0 * M_PI / TRIG_MAX_ANGLE)
                   * TRIG_MAX_RATIO);
}
"""

DRIVER = r"""
int main(void) {
  initialize_solver_workspace();
  const Vec2 center = make_vec2(100.0f, 114.0f);
  int hour, minute;
  while (scanf("%d %d", &hour, &minute) == 2) {
    const CenterlineResult r = build_centerline(
      center, 100.0f,
      hour_to_pebble_angle(hour, minute),
      minute_to_pebble_angle(minute));
    /* Arc lengths first so the T line can carry the total, then the polygon,
       whose own loop prints the C lines.  update_cumulative_lengths is
       idempotent, so build_stroke_polygon repeating it is harmless. */
    update_cumulative_lengths();
    printf("T %d %d %u %.6f\n",
           hour, minute, r.pivot_index,
           s_cumulative_length[CENTERLINE_POINT_COUNT - 1]);

    build_stroke_polygon(r.pivot_index);
    for (int i = 0; i < POLYGON_POINT_COUNT; ++i) {
      printf("P %d %d %d\n", i, s_polygon_points[i].x, s_polygon_points[i].y);
    }
  }
  return 0;
}
"""


def build(directory, overrides=None, patches=None, stub=None, driver=None,
          name="geometry", cflags=(), sources=(), ldflags=("-lm",)):
    """Extract the geometry half of main.c, optionally altered, and compile it.

    `overrides` maps a `#define` name to a replacement value; the define line is
    rewritten in the *extracted copy*. `-Dname=value` will not do: the defines
    are unguarded, so the command line would collide with them.

    `patches` is a list of (old, new) text substitutions for experiments that
    need a different function body rather than a different constant. Each must
    match exactly once, or it raises rather than silently compiling the
    unmodified code.

    `main.c` is never written to.
    """
    source = open(MAIN_C).read()
    cut = source.index("/* ------------------------------------------------"
                       "------------------------- */\n/* Geometry cache")
    body = source[:cut].replace("#include <pebble.h>", "", 1)

    # Instrument build_stroke_polygon's own loop, so the reported widths are the
    # ones the polygon was built from, not a re-derivation of them.
    anchor = """    const float half_width =
      polygon_width * 0.5f;"""
    if body.count(anchor) != 1:
        raise SystemExit("could not find the half_width anchor to instrument")
    body = body.replace(anchor, anchor + """

    printf("C %d %.9g %.9g %.9g %.9g %.9g\\n", index,
           s_centerline[index].x, s_centerline[index].y,
           stroke_width, polygon_width, s_cumulative_length[index]);""")

    for define, value in (overrides or {}).items():
        pattern = re.compile(r"^#define[ \t]+" + re.escape(define) + r"[ \t]+.*$",
                             re.MULTILINE)
        body, count = pattern.subn(f"#define {define} {value}", body)
        if count != 1:
            raise SystemExit(f"override {define}: matched {count} define lines")

    for old, new in (patches or ()):
        if body.count(old) != 1:
            raise SystemExit(f"patch matched {body.count(old)} times, want 1:"
                             f"\n{old[:200]}")
        body = body.replace(old, new)

    path = os.path.join(directory, name + ".c")
    open(path, "w").write((STUB if stub is None else stub) + body
                          + (DRIVER if driver is None else driver))
    binary = os.path.join(directory, name)
    subprocess.run(["gcc", "-std=gnu11", "-O2", "-w", *cflags, "-o", binary,
                    path, *sources, *ldflags], check=True)
    return binary


def gather(times=None, overrides=None, patches=None):
    """The centerline and integer polygon for each time, without drawing.

    Each frame: hour, minute, pivot (index), total (arc length), centerline
    (x, y, stroke width, polygon width) per sample, polygon (integer points).
    """
    with tempfile.TemporaryDirectory() as directory:
        binary = build(directory, overrides, patches)
        payload = "\n".join(f"{h} {m}" for h, m in (times or TIMES)) + "\n"
        result = subprocess.run([binary], input=payload, capture_output=True,
                                text=True, check=True)
    frames, current = [], None
    for line in result.stdout.splitlines():
        field = line.split()
        if field[0] == "T":
            current = dict(hour=int(field[1]), minute=int(field[2]),
                           pivot=int(field[3]), total=float(field[4]),
                           centerline=[], polygon=[])
            frames.append(current)
        elif field[0] == "C":
            current["centerline"].append(
                (float(field[2]), float(field[3]), float(field[4]),
                 float(field[5])))
        else:
            current["polygon"].append((int(field[2]), int(field[3])))
    return frames
