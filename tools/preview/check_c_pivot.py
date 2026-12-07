#!/usr/bin/env python3
"""Check the pivot rule in src/c/main.c against the Python reference.

    python3 tools/preview/check_c_pivot.py

It lifts `calculate_pivot_point` and the handful of vector helpers it uses
straight out of `main.c`, compiles them, and compares the result against the D1
rule as written in docs/stroke-design.md, evaluated independently in Python, at
every hand position in six stem configurations.  If the two ever disagree, the
C was edited without the design or the design without the C.

D1: with u_h, u_m the unit radials to the two stem ends, r_h, r_m their
distances from the centre and delta the angle between them,

    s = min(r_h, r_m) cos(delta/2) sin(delta/2) / (1 + sin(delta/2))
    P = C + s unit(u_h + u_m)              (P = C when the hands are opposed)

Needs a C compiler, which nothing else here does, so it is a separate script
rather than folded into another check.
"""
from __future__ import annotations

import math
import os
import re
import subprocess
import sys
import tempfile

MAIN_C = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "..", "..", "src", "c", "main.c")

#: Lifted verbatim, in dependency order.
WANTED = (
    "static float square_root_float(",
    "static Vec2 make_vec2(",
    "static Vec2 add_vec2(",
    "static Vec2 subtract_vec2(",
    "static Vec2 multiply_vec2(",
    "static float dot_vec2(",
    "static float length_vec2(",
    "static Vec2 normalize_vec2(",
    "static float distance_between(",
    "static Vec2 direction_between(",
    "static Vec2 calculate_pivot_point(",
)

#: float32 against float64, over a 100 px face.
TOLERANCE_PX = 1e-3

CENTRE = (100.0, 114.0)
FACE = 100.0

#: Stem-end radii as fractions of the face radius: (name, r_h, r_m). The first
#: is today's (hour 0.60 x 0.75, minute 0.90 x 0.60); the rest stress unequal,
#: short, long, equal and swapped stems.
STEM_CONFIGS = (
    ("current", 0.45, 0.54),
    ("strong-asym", 0.30, 0.70),
    ("short", 0.25, 0.30),
    ("long", 0.56, 0.75),
    ("symmetric", 0.50, 0.50),
    ("swapped", 0.54, 0.45),
)


def separation_degrees(hour, minute):
    d = abs((30.0 * (hour % 12) + 0.5 * minute) - 6.0 * minute) % 360.0
    return min(d, 360.0 - d)


def on_clock(degrees, radius):
    a = math.radians(degrees)
    return (CENTRE[0] + radius * math.sin(a), CENTRE[1] - radius * math.cos(a))


def d1(centre, a, b):
    """The D1 pivot, from the design rather than from the C."""
    ha = (a[0] - centre[0], a[1] - centre[1])
    mb = (b[0] - centre[0], b[1] - centre[1])
    r_h, r_m = math.hypot(*ha), math.hypot(*mb)
    u_h, u_m = (ha[0] / r_h, ha[1] / r_h), (mb[0] / r_m, mb[1] / r_m)
    total = (u_h[0] + u_m[0], u_h[1] + u_m[1])
    length = math.hypot(*total)
    if length < 1e-9:
        return centre
    half = math.acos(max(-1.0, min(1.0, u_h[0] * u_m[0] + u_h[1] * u_m[1]))) / 2
    s = min(r_h, r_m) * math.cos(half) * math.sin(half) / (1.0 + math.sin(half))
    return (centre[0] + s * total[0] / length, centre[1] + s * total[1] / length)

DRIVER = """
int main(void) {
  float cx, cy, ax, ay, bx, by;
  while (scanf("%f %f %f %f %f %f", &cx, &cy, &ax, &ay, &bx, &by) == 6) {
    Vec2 c = { cx, cy }, a = { ax, ay }, b = { bx, by };
    Vec2 r = calculate_pivot_point(c, direction_between(c, a), direction_between(c, b),
                                   distance_between(c, a), distance_between(c, b));
    printf("%.9f %.9f\\n", r.x, r.y);
  }
  return 0;
}
"""


def extract(source: str, signature: str) -> str:
    """One function, by brace matching from its signature."""
    start = source.index(signature)
    depth, index = 0, source.index("{", start)
    while True:
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                break
        index += 1
    return source[start:index + 1] + "\n"


def build(directory: str) -> str:
    source = open(MAIN_C).read()
    epsilon = re.search(r"#define VECTOR_EPSILON (\S+)", source).group(1)
    pieces = [
        "#include <stdio.h>",
        "#include <stdint.h>",
        "#include <stdbool.h>",
        f"#define VECTOR_EPSILON {epsilon}",
        "typedef struct {\n  float x;\n  float y;\n} Vec2;",
    ]
    pieces += [extract(source, signature) for signature in WANTED]
    pieces.append(DRIVER)

    path = os.path.join(directory, "pivot.c")
    open(path, "w").write("\n".join(pieces))
    binary = os.path.join(directory, "pivot")
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-o", binary, path, "-lm"], check=True)
    return binary


def main() -> int:
    cases, expected = [], []
    for name, r_h, r_m in STEM_CONFIGS:
        for hour in range(12):
            for minute in range(60):
                a = on_clock(30.0 * hour + 0.5 * minute, r_h * FACE)
                b = on_clock(6.0 * minute, r_m * FACE)
                cases.append(f"{CENTRE[0]:.9f} {CENTRE[1]:.9f} {a[0]:.9f} "
                             f"{a[1]:.9f} {b[0]:.9f} {b[1]:.9f}")
                expected.append((d1(CENTRE, a, b), name, hour, minute))

    with tempfile.TemporaryDirectory() as directory:
        binary = build(directory)
        print(f"compiled {len(WANTED)} functions out of main.c, no warnings")
        output = subprocess.run([binary], input="\n".join(cases) + "\n",
                                capture_output=True, text=True, check=True)

    got = [tuple(float(v) for v in line.split())
           for line in output.stdout.splitlines()]
    if len(got) != len(expected):
        print(f"FAIL: {len(got)} results for {len(expected)} cases")
        return 1

    worst = (0.0, None)
    for (point, name, hour, minute), row in zip(expected, got):
        error = math.hypot(row[0] - point[0], row[1] - point[1])
        if error > worst[0]:
            worst = (error, (name, hour, minute))

    overlap_worst = 0.0
    for (point, name, hour, minute), row in zip(expected, got):
        if separation_degrees(hour, minute) < 1e-9:
            overlap_worst = max(overlap_worst, math.hypot(
                row[0] - CENTRE[0], row[1] - CENTRE[1]))

    print(f"checked {len(got)} positions across {len(STEM_CONFIGS)} stem "
          f"configurations")
    print(f"  worst disagreement with the model: {worst[0]:.2e} px at {worst[1]}")
    print(f"  pivot at exact overlap, worst over configs: {overlap_worst:.2e} px "
          "from the centre")
    if worst[0] > TOLERANCE_PX:
        print(f"FAIL: above the {TOLERANCE_PX} px tolerance")
        return 1
    if overlap_worst != 0.0:
        print("FAIL: the pivot must be exactly on the centre at overlap")
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
