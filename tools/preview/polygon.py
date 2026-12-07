"""The stroke polygon, rebuilt in Python the way build_stroke_polygon builds it.

For drawing a width profile that is not (yet) in main.c through the firmware
rasterizer: take main.c's own centerline, apply widths, and hand the polygon to
`raster.render_polygons`. check_raster.py check 10 holds this to the C: fed the
C's own widths, the result is pixel-identical to what main.c draws.
"""
from __future__ import annotations

import math


def unit(a, b):
    d = (b[0] - a[0], b[1] - a[1])
    n = math.hypot(*d)
    return (0.0, -1.0) if n < 1e-9 else (d[0] / n, d[1] / n)


def bisector_tangents(points):
    """calculate_centerline_tangent: the bisector of the two adjacent chords,
    and the single chord at either end."""
    n = len(points)
    out = []
    for i in range(n):
        if i == 0:
            out.append(unit(points[0], points[1]))
        elif i == n - 1:
            out.append(unit(points[-2], points[-1]))
        else:
            a = unit(points[i - 1], points[i])
            b = unit(points[i], points[i + 1])
            s = (a[0] + b[0], a[1] + b[1])
            m = math.hypot(*s)
            out.append(b if m < 1e-9 else (s[0] / m, s[1] / m))
    return out


def polygon_from(points, widths, tangents):
    """Left side out to the minute tip, right side back; `widths` are polygon
    widths (stroke width minus OUTLINE_WIDTH_COMPENSATION, floored at 0)."""
    n = len(points)
    left = [None] * n
    right = [None] * n
    for i in range(n):
        t = tangents[i]
        nx, ny = -t[1], t[0]
        half = max(0.0, widths[i]) * 0.5
        left[i] = (points[i][0] + nx * half, points[i][1] + ny * half)
        right[i] = (points[i][0] - nx * half, points[i][1] - ny * half)
    left[-1] = right[-1] = points[-1]          # the minute tip collapse
    return left + right[::-1]


def _round(v):
    return int(v + 0.5) if v >= 0 else int(v - 0.5)


def rounded(points):
    """vec2_to_gpoint: round half away from zero."""
    return [(_round(x), _round(y)) for x, y in points]


TIE_TOLERANCE = 1e-4   # ROUNDING_TIE_TOLERANCE


def _round_toward(v, reference):
    nearest = _round(v)
    offset = v - nearest
    if abs(abs(offset) - 0.5) >= TIE_TOLERANCE:
        return nearest
    other = nearest + 1 if offset > 0 else nearest - 1
    return other if abs(other - reference) < abs(nearest - reference) else nearest


def rounded_toward(polygon, points):
    """build_stroke_polygon's rounding: a vertex halfway between two pixels goes
    to the one nearer its centerline sample (vec2_to_gpoint_toward). The
    polygon runs out along one side and back along the other, so vertex i and
    vertex 2n-1-i both belong to sample i. Returned as floats, ready for
    `raster.render_polygons`, whose plain rounding leaves them unchanged."""
    references = list(points) + list(points)[::-1]
    return [(float(_round_toward(x, cx)), float(_round_toward(y, cy)))
            for (x, y), (cx, cy) in zip(polygon, references)]
