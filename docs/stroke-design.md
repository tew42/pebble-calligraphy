# Calligraphy stroke: design record

The Calligraphy watchface draws the hour and minute hands as one continuous
pen stroke: a straight hour stem, a curved connector through the middle of the
face, and a straight minute stem. This record covers how that stroke is
shaped (the connector and the pivot that controls it, the width along the
stroke) and how it is drawn. For each topic it gives what was considered, how
it was studied, and what was decided.

It lives on the `tools` branch next to the harness that produced it
(`tools/preview`). The study scripts have been retired; the appendix specifies
each study well enough to rebuild it on the harness.

## 1. Current design

**In `main.c` (branch `main`):**

| part | design |
| --- | --- |
| Hands | minute 90% of R, hour 67% of the minute hand, by default (R = half the shorter screen side, 100 px on emery) |
| Stems | straight radial runs: the outer 25% of the hour hand, 40% of the minute hand |
| Connector | two cubic Hermite pieces joined at a pivot P, their tangents the closed-form minimum of the bending energy |
| Pivot (D1) | `P = C + s unit(u_h + u_m)`, `s = min(r_h, r_m) cos(d/2) sin(d/2) / (1 + sin(d/2))` |
| Width | hour tip 1/2 of the body (stroke weight, 6 px on emery and 8 on gabbro by default), swelling to the body over 1/3 of the body's width of arc (2 px), then `w = t + (body - t)(1 - u)^2` to the minute tip t (1 px by default); a wider minute tip ends in a short release to a point (5.7) |
| Sampling | the swell (and any minute release) at about 1 px spacing, one segment for the rest of each stem, ceil(sqrt(1.04 R / 0.25)) on the connector: 26 samples on emery, 29 on gabbro |
| Settings | each hand's length and width (the hour hand's sets the stroke weight, the minute hand's is its tip), and the stroke and background colors, set from a Clay page on the phone (section 8) |
| Drawing | antialiased fill of the stroke polygon (1 px narrower than the width), antialiased 1 px outline, hard 1 px core along the minute half; outline vertices halfway between pixels round toward the centerline |

`C` is the watch centre; `u_h`, `u_m` are the unit radials to the inner stem
ends; `r_h = 0.45 R` and `r_m = 0.54 R` are their radii; `d` is the angle
between the hands; `u` runs along the arc from the end of the swell (0) to the
minute tip (1).

**Open:** section 9.

## 2. How things were studied

- **The clock.** Unless stated, every measurement covers all 720 minutes of the
  12-hour cycle. The hour hand is at 30h + 0.5m degrees and the minute hand at
  6m, so `d` moves in 0.5-degree steps. Near overlap, specific minutes give
  specific separations: 12:00 is 0, 02:11 and 09:49 are 0.5, 07:38 is 1.0, and
  so on.
- **Stem configurations.** Connector studies were repeated on six stem
  geometries, given as stem-end radii in units of R: current 0.45 / 0.54,
  symmetric 0.50 / 0.50, swapped 0.54 / 0.45, strong-asym 0.30 / 0.70, short
  0.25 / 0.30, long 0.56 / 0.75.
- **Centerline studies** (section 4) used a Python port of `build_centerline`
  with the pivot rule or the connector swappable.
- **Stroke studies** (sections 5 to 7) compiled the geometry half of `main.c`
  itself, with `#define` overrides or text patches, and drew it with **the
  firmware's own rasterizer**, vendored from PebbleOS. That renderer reproduces
  five of the firmware's `gpath` test images and ten emulator captures
  (separations 0 to 180 degrees) with 0 differing pixels. Width profiles not yet
  in `main.c` were built in Python on `main.c`'s own centerline and drawn
  through the same passes; given the C's widths, that path is pixel-identical
  to the C.
- **Pricing a change.** Differing pixels over the clock, split into ink
  appearing, ink vanishing, one grey level and two or more. A bare total hides
  whether a change is a shape change or rounding noise.

## 3. How the watch draws, and what that bounds

These properties of the firmware rasterizer were read from its source and
confirmed on its test images. They bound every width decision.

- **The fill does not antialias in effect.** The antialiased fill erodes each
  span by a pixel at both ends and writes the partial coverage one pixel
  inside the edge. For a near-vertical or exactly 45-degree band it is
  byte-identical to the plain fill. The visible soft edge comes from the 1 px
  outline pass, which is itself drawn hard at horizontal, vertical and 45
  degrees.
- **The fill is the stroke width minus 1 px** (`OUTLINE_WIDTH_COMPENSATION`),
  and the outline restores the eroded pixel. Where the width falls to about
  2 px the fill gives out and the stroke is drawn by the outline and core
  alone: at 10:10 the fill covers 56% of the arc from the swell to the minute
  tip.
- **Four grey levels** (0, 1/3, 2/3, 1), not 256.
- **Filled paths take integer vertices only.** The one rounding in the drawing
  is on the polygon vertices (0.38 px mean, 0.71 px max), and the outline
  traces the same integers. Of 49 samples only about ten distinct drawn widths
  survive, so **two profiles within about 0.3 px of each other are the same
  drawing.**
- **Self-overlap.** Per scanline the fill pairs the j-th upward crossing with
  the j-th downward one rather than computing a true nonzero union. Where the
  stroke overlaps itself near hand overlap, the only non-white pixels where
  both strands call for ink are 37 px over 9 minutes, all on the shared
  antialiased edge, and drawing the two halves as separate paths changes 3 of
  them. No defect.

## 4. The connector and its pivot

### 4.1 The geometry, and the requirement

Both stems are radial and the connector joins them tangentially, so both
tangent lines pass through the watch centre. **The connector is always a
rounding of the corner `(A, C, B)`**: apex at the centre, legs ending at the
inner stem ends A and B, tangent turning by exactly 180 - d degrees. The only
freedom is how that turn is distributed. Everything below rests on this.

The requirement changed once.

- **First study (September).** The stroke was to pass through the watch
  centre at every minute. Measured by the centerline's closest approach to the
  centre.
- **All later work.** The pivot moves off the centre as the hands open: on it at
  overlap (at most 2 px off), clearly off it at quadrature. In addition: `|k|`
  rises to a single peak at the pivot through the working range (no "W" that
  flattens around the pivot); no swerve to the wrong side of the chord; no
  tuned constants; and the rule follows the stems if they change. The degenerate
  ends (d below about 5 or above about 175 degrees) are exempt from the
  single-peak test.

### 4.2 The rule that was there

    s = 0.15 R shape(|sin d|) sqrt(cos(d/2)),   shape(x) = 1.5x / (1 + 0.5x)

Four tuned choices (0.15, 0.5, `|sin d|`, the `sqrt(cos)` factor), two of them
overlapping bumps that multiply into a 13.1 px peak at d = 75. Anchored to the
face radius, so the peak is 13.1 px whatever the stems do: on short stems the
pivot goes past the single-peak limit (99% dip; 22% on strong-asym). Its depth
is nonetheless the curve later derived, within 1-4% out to d = 105.

### 4.3 What was considered

| family | members | verdict |
| --- | --- | --- |
| Through the centre (September; A0) | old rule's guide point moved to the centre, also with equal stems; rational conic on (A, C, B) with weight tan or tan^2 of half the turn; cubic with both handles at the centre (lambda 1) or overshooting it (4/3); swing about the centre with the turn spread over a window (fixed 12 px, set for a 5 px fold radius, or 0.40 R d/180), or no window (a hard corner); swing with one extra revolution; stems shortened with d and a biarc between; controls: circular biarc, Euler spiral | Guide point at the centre, overshooting cubic, swings and loop reach the centre at every minute (at most 0.2 px). The conics miss by up to 17.4 / 18.9 px (at d = 90 / 110), the plain cubic by 12.4 px at overlap, the shrinking corner by 10.4 px (d = 85), the smooth controls by 43-45 px at overlap. The study favored the guide point at the centre. Superseded by the changed requirement: pinned to the centre, the later measures give the tightest corners of any candidate (7.7 px radius at d >= 90), visibly pinched |
| Placed pivot, round 1 (A1) | C0 the old rule; depth = openness sin^2(d/2) times the triangle ceiling, at four tilts (C1 bisector, C7 chord midpoint, C8 hand-length weighted, C9 perpendicular foot); C2 stem separation; C3 a fraction of the centre-to-chord distance; C4 openness^0.5 and ^2; C5 always on the centre; C6 a bow across the hands' axis | Any pivot inside the triangle (A, C, B) avoids swerve; C6 is outside it and swerves 1.9 px. C1, C2, C4^0.5 and C7-C9 flatten into a "W" at mid separations (dip 92-100% at 10:10). Tilt is free once the depth is inside the limit (0% dip for tilts 0.30 to 0.70) |
| Placed pivot, round 2 (A1) | D1 = arc-apex ceiling x sin(d/2); D2, D3 the same with softer factors; DC the ceiling itself; C3, and C3o = C3 x sin(d/2) | D1, D2, D3, C3 and C3o are single-peaked in every stem configuration; DC flattens 95% |
| Prescribed curvature (A2, A3, A4) | F1 Beta-shaped k over the whole connector; humps between straight radial runs: F2 trapezoid, F3 raised cosine, F4 constant (line-arc-line); F5 / F6 cosine-tapered plateau, F6 taking the smoothest taper that reaches D1's depth; A1 skewed hump | k never changes sign (below). F6 is the best of them |
| Not built | clothoid pair (F2 without the plateau); biarc (k jumps three times); spiral Hermite (cannot have k = 0 at both ends); k made asymmetric from the hand lengths (conflicts with any closed form) | nothing measured left for them to fix |

### 4.4 Findings that decided it

- **The binding ceiling is the constant-curvature apex.** The circle tangent
  to a stem's radial at its inner end, centred on the bisector, crosses the
  bisector at `r cos(d/2) / (1 + sin(d/2))`, and the shorter stem governs. This
  tracks the bisected single-peak limit within 1-3% at every separation, and a
  rule's depth over it predicts the "W": every passing rule stays at or below
  1.00, every failing one reaches 1.51 or more. The triangle bound used in round
  1 is about 1.8 times too loose.
- **D1 spends that ceiling by `sin(d/2)`.** No constants, homogeneous in the
  stem radii, exactly on the centre at overlap, inside the triangle, and within
  1-4% of the old rule's depth out to d = 105, so it does not change the look.
- **The cubic connector's one visible defect is a reverse bend.** Under D1, k
  changes sign somewhere along the connector at 36% of positions: worst reverse
  turn 1.91 degrees on current stems, 6.03 on strong-asym; worst gap to a
  monotone-curvature curve at the same depth 1.14 px, near d = 50. Curvature
  steps are invisible by comparison: D1's step at the stem junction moves the
  curve 0.003 px over one pixel of arc, F4's jump 0.016 px.
- **Prescribed curvature removes it.** F1-F4 never change sign at any position
  in any stem configuration (reverse turn 0.00), and the humps meet the stems
  with exactly zero k. F4 is the arc-apex fillet itself, and driving it to D1's
  depth gives the tangent length `min(r_h, r_m) sin(d/2)`: D1 is in effect a
  cubic approximation to a line-arc-line fillet.
- **Depth and smoothness are one axis.** Smoother humps reach less depth (F3
  runs out of stem past d = 83). F6's taper is a universal function of d alone
  (the stems cancel); it is a pure raised cosine out to d = 82, and matches D1's
  depth everywhere with zero reverse turn. More depth than D1 is barely
  available: at most 1/sin(d/2) times D1, which is 1.0 at opposition, and past
  1.15x no single-signed profile reaches it at wide separations.
- **The overlap spec fixes `sin(d/2)` to the first power.** With
  `sin(d/2)^p`, the pivot one minute after overlap is 2.0 px off the centre at
  p = 1, 4.2 at 0.75 and 9.0 at 0.5.
- **Skewing the hump (A1)** turns a longer stem's surplus into depth reach and
  gains nothing when the stems are equal (0.73 px less shortfall than F3 on
  current stems, 2.0 on strong-asym); F6 reaches the depth everywhere without
  it.

The families side by side (A4), on current stems with the range over all six
stem configurations in brackets. F2-F4 were asked for D1's depth; F2 and F3
run out of stem and fall short of it at d = 90. Every family is exactly on the
centre at overlap in every configuration.

| family | worst reverse turn (deg) | k at the stem junctions, of peak | positions where k changes sign | depth at d = 90 (px) |
| --- | --- | --- | --- | --- |
| C0 old rule | 1.93 (0.98-5.41) | 0.46 (0.45-1.00) | 59% (12-84%) | 12.61 (12.61 in all) |
| C1 | 6.55 (6.52-7.46) | 1.00 (1.00 in all) | 61% (58-72%) | 17.36 (9.64-22.67) |
| D1 | 1.91 (1.68-6.03) | 0.82 (0.77-1.00) | 36% (19-82%) | 13.18 (7.32-16.40) |
| F1 Beta | 0 | 0 | 0% | 13.16 (7.31-16.37) |
| F2 trapezoid | 0 | 0 | 0% | 10.12 (5.62-12.59) |
| F3 raised cosine | 0 | 0 | 0% | 8.59 (4.77-10.69) |
| F4 line-arc-line | 0 | 0 | 0% | 13.18 (7.32-16.40) |

### 4.5 Decision

- **D1 shipped**, replacing the old rule and its four constants. Depth against
  the old rule on the shipped stems:

  | d | 27.5 | 66 | 88 | 121 | 154 |
  | --- | --- | --- | --- | --- | --- |
  | D1 | 8.39 | 13.31 | 13.27 | 10.31 | 5.00 |
  | old rule | 8.32 | 12.92 | 12.72 | 9.47 | 3.84 |

  Written as `cos / (1 + sin)`, so it needs only square roots and has no 0/0 at
  opposition. `check_c_pivot.py` holds the C to the formula (worst 2.2e-4 px
  over the clock in six stem configurations).
- **The minimum-bending Hermite pieces were kept.** F6 is the replacement if
  the reverse bend is ever judged worth removing. The tangents were first a
  regularised 4x4 Gauss-Jordan solve; eliminating the two end magnitudes
  leaves a 2x2 system for the pivot tangent whose eigenvalues are at least
  6/L1 + 6/L2, so it always solves, in closed form. It moves the centerline
  at most 0.017 px against the regularised solve (the regularisation's own
  effect), and the end tangents never fall below 1.0.
- **Stem-ratio budget**, for keeping D1 if stems become settings:
  `3/5 <= r_m / r_h <= 5/3`. The reverse turn depends only on
  `|log(r_m / r_h)|` and is scale-invariant in degrees; at either end of the
  range it is 3.54 degrees at d = 55. Shipped: ratio 1.20, 1.91 degrees. The
  pixel cost grows with stem length (0.30 px at ratio 1.20 with the largest
  stems that fit). The budget applies to the inner radii, `r = L (1 - stem)`,
  not to the stem fractions.

## 5. The width along the stroke

### 5.1 What it was

Hour tip 3 px, swelling to a 6 px body over 5% of the hour side; a smoothstep
down to `MIDDLE_WIDTH` 3 px at the pivot; a smoothstep to the 1 px minute tip.
Two modifiers: a near-overlap **waist term** thinning the pivot toward 1 px as
the hands close (active below d = 3.8), and a **pressure** multiplier
`1 + 0.20 * 4p(1-p)(p_pivot - p)`.

### 5.2 One curve, not four mechanisms

The two smoothsteps, the waist and the pressure are all perturbations of one
function: the width from the end of the hour swell to the minute tip.
Everything in this section was studied as that curve (A7).

### 5.3 What was considered

| question | studied | result | decision |
| --- | --- | --- | --- |
| Pressure multiplier | 0, 0.20, 1.0, 2.0, and 2.0 centred on the pivot | At 0.20 it moves widths by at most 0.13 px: about 20 px a frame of balanced edge noise. Amplified, it only thickens the whole stroke. A heavier-before, lighter-after multiplier on a profile that already falls from heavy to light just steepens the fall; the taper's exponent is the same control | **deleted** |
| Waist term (thinning near overlap) | as shipped; deleted; retuned to act out to d = 26; a curvature rule `w <= 2R`, plain and spread over +-4 px; band and floor variants | Its purpose is to stop the pivot reading as a broad blob, which is the width at the pivot, so it belongs to the profile. Under the quadratic the pivot is about 2.9 px; removing the term changes 13 minutes (all within 3 degrees of overlap), ink only added | **deleted** |
| Easing of the two smoothsteps | linear, smoothstep, smootherstep, half-cosine | any easing between widths 3 px apart moves the width at most about 0.3 px: indistinguishable | not a lever |
| Holding the body, then tapering | body held to 40% or 70% of the hour side | 1.2 / 2.1 px departures; reads as a held bar | not pursued |
| Value and place of the pivot width | two smoothsteps through 2, 2.5, 3, 4 px; 3 px at the arc's midpoint or one third | the pivot sits at 0.37-0.39 of the profile's arc on every minute, so a control value need not know where the pivot is (one third is within 0.40 px) | led to the next row |
| Shapes with no control value | one smoothstep; hold 10 / 20 / 30 px then smoothstep; linear; powers 0.5, 2, 3; quarter ellipse | one smoothstep puts 4.33-4.45 px at the pivot, linear 4.06-4.15 (both heavy); power 2 puts 2.87-2.98 and stays within 0.65 px of the old profile everywhere | **quadratic chosen**, `MIDDLE_WIDTH` removed |
| Exponent | p = 1.5, 2, 2.5, 3 | each half step moves the pivot about 0.5 px, ink in one direction only; the fill covers 66 / 56 / 49 / 43% of the arc at 10:10 | **p = 2** |
| Asymmetry along the length | skew `(1 - u^a)^2`, a = 0.5, 1.5, 2; different falls either side of the pivot; a 1-2 px bulge or 1.5 px pinch at the pivot | the skew changes character rather than tuning it (1.7 to 4.7 px at the pivot); the split falls depart at most 0.6 px; 1 px features sit at the visibility floor (about 21 px a frame) | rejected: a parameter with nothing to show |
| Asymmetry about the centerline | width shared unevenly between the edges: more on the outside of the bend; a constant spine on one side; the heavier edge facing a fixed screen direction | Uneven sharing is, to first order, a centred stroke on a shifted centerline. Outside-of-bend is a weaker pivot pull (at k = 0.5: 25% of D1's pull at d = 5, 5% at 30, under 2% from 90 up). Spine and screen move the radial stems off the centre, up to 2.5 px on the hour body, which reads as a misaligned hand | rejected; placing the turn stays the pull's job |
| Nib model | `w = W abs(sin(theta - theta_nib))` | the minute hand would pass the nib's null twice an hour and nearly vanish | rejected |

### 5.4 Robustness of the quadratic

Re-run with `main.c` compiled at other settings (each first checked
pixel-identical to the C), tip = body / 2:

| hands (of R), body | pivot's place in the arc | quadratic at the pivot | old pivot value |
| --- | --- | --- | --- |
| 0.60 / 0.90, 6 px (shipped) | 0.371-0.388 | 2.87-2.98 | 3 |
| 0.50 / 0.90, 6 px | 0.323-0.345 | 3.14-3.29 | 3 |
| 0.70 / 0.90, 6 px | 0.414-0.425 | 2.65-2.71 | 3 |
| 0.60 / 0.75, 6 px | 0.423-0.432 | 2.61-2.67 | 3 |
| 0.50 / 0.75, 6 px | 0.371-0.388 | 2.87-2.98 | 3 |
| 0.55 / 0.95, 6 px | 0.334-0.355 | 3.08-3.22 | 3 |
| 0.60 / 0.90, 4 px | 0.375-0.392 | 2.11-2.17 | 2 |
| 0.60 / 0.90, 8 px | 0.367-0.384 | 3.66-3.81 | 4 |
| 0.60 / 0.90, 10 px | 0.363-0.379 | 4.47-4.66 | 5 |
| 0.60 / 0.90, 12 px | 0.358-0.375 | 5.30-5.53 | 6 |

The pivot's place depends on the hands' proportion, not their size. With
thickness the quadratic falls further below half the body (the minute tip stays
1 px), every change against the old value being ink removed: the direction
the waist term was meant to push.

### 5.5 The fold at the pivot

Where half the fill exceeds the turning radius, the inner edge loops back on
itself at the pivot: on 111 minutes at the 6 px body (out to d = 27.5) and 157
at 12 px (out to 39). At both widths there are **no holes** (no black pixel 1 px
or more inside the ink). At 12 px, between about 10 and 25 degrees, the notch
inside the turn fills solid and the pivot reads as a wedge rather than a V; if
that is unwanted at larger widths, the remedy is the pull or the connector, not
the width. The centerline is sharpest at d = 5-11 (radius 0.14-0.16 px), not at
exact overlap, where the fold is a clean reversal.

### 5.6 The hour tip

The tip width is t x body and the swell length q x body, so each choice is one
shape at every size: each edge rises at a slope of `(1 - t) / (2q)`.

- **Swell length.** 5% of the hour side drifted between 2.51 and 3.00 px with
  the time. Ratios q from 0 to 1 were drawn at bodies 4-12 px: at 4-6 px
  everything from 1/4 to 2/3 differs by under a pixel; from 8 px up, 1/4 gives a
  blunt end, 5/12-1/2 a rounded nose, 2/3 and above a bullet. **Chosen: 1/3 of
  the body.**
- **Tip width.** t = 1/4, 1/3, 1/2, 2/3, 3/4 (edges at 48, 45, 37, 27, 21
  degrees with q = 1/3). **Chosen: 1/2**; it reads most natural and squares its
  corner least (below). A tip of 1 px or less has no fill at all.
- **Square corners at small bodies.** At a 4 px body the tip fits in about 3 x 3
  pixels and every vertex rounds onto the lattice, so the corner comes out
  either chamfered or as a hard horizontal run meeting a hard vertical one,
  depending on the rounding minute by minute. Share of minutes with a square
  corner (hands more than 15 degrees apart):

  | tip rule | 4 px | 6 px | 8 px |
  | --- | --- | --- | --- |
  | 1/4, 1/3, 2/3, 3/4 | 32-37% | 14-31% | 7-22% |
  | **1/2** | 37.5% | **9.9%** | **7.3%** |
  | floors `max(3, b/2)`, `min(b/2, b - 3)` | 32-33% | 9.9% | 7.3% |

  No floor helps at 4 px; it only moves which minutes. A minimum body of 5-6 px
  would, or rounding the cap so its corners always chamfer (not measured).

### 5.7 The minute end

The outline used to close to a single point at the minute tip whatever the
width. That agrees with the quadratic only while the minute tip is 1 px (fill
0); for a tip t > 1 the edges ran straight from the minute stem's start to the
point instead of following the quadratic to t: (t - 1) / 2 px off per edge at
the tip, 1 px at t = 3, 2 px at t = 5, spread over the whole one-segment
minute stem. Rendered at t = 1, 3, 5 (6 on gabbro), at 10:10, 01:50, 03:00,
07:20 (A10):

| end | result |
| --- | --- |
| point (as was) | identical at 1 px; at 3-5 px the width piles up inside the stem and the hand ends in a long spike |
| flat cut at t | honours the quadratic; reads as chopped off, and its square corners round unevenly on diagonals |
| flat cut, then a release to a point over t / 3 of arc (the hour swell mirrored) | a short rounded or chamfered nose; at 03:00 and t = 3 a one-pixel pip from the release's lone sample |
| two or three uneven prongs ("dry brush") over t of arc | at 3 px they collapse into a slanted flat end; at 5-6 px they show near the axes but turn into grey speckle on diagonals, and change minute to minute |
| a single slanted cut | not rendered |

**Decided:** the flat cut plus release, with the release at t / 3 untuned. At
the 1 px default there is no release and the drawing is unchanged. Tuning
the release length and the alternatives (slanted cut, prongs from 5 px up) are
open.

## 6. Sampling

Before: 49 samples, a fixed 8 segments on the hour stem, 30 on the connector
and 10 on the minute stem, whatever the face size or width.

**Rule, in `main.c` (A9).** Per piece, the fewest segments that
keep the drawn edge within ε = 1/4 px of the true edge (the vertex rounding is
0.38 px on average), with spacing no closer than about 1 px.

| piece | limited by | segments | emery | gabbro |
| --- | --- | --- | --- | --- |
| hour swell, minute release | the 1 px spacing floor (the swell's curve alone would allow 0.9-1.3 px) | ceil(body / 3); ceil(t / 3), none at t = 1 | 2 (4 at 12 px); 0 | 2 (4 at 12 px); 0 |
| rest of each stem | nothing: the quadratic stays within 1/4 px over a whole stem | 1 | 1 | 1 |
| connector | edge error, which grows with R and falls with the square of the count | ceil(sqrt(1.04 R / ε)) | 21 | 24 |

That is 26 samples on emery and 29 on gabbro, against 49; square roots per
rebuild fall from 202 to 112 on emery. Measured over the clock
on both boards, at 6 and 12 px bodies, with tip 1/2 and swell 1/3:

- **Edge error stays under ε:** worst 0.18 px on emery and 0.19 on gabbro, all
  of it on the connector. The old counts exceed ε at the hour tip as soon as
  the swell scales with the body: 0.22 px on emery at 12 px, 0.32 / 0.44 px on
  gabbro at 6 / 12 px.
- **The connector count is set by the edge error, not by the overlap spec.**
  The pivot is always a sample, so the closest approach to the centre near
  overlap is the same at every count (within 0.07 px of the true curve on
  emery, 0.09 on gabbro). Pixel counts cannot rank connector counts: one
  segment more or less already re-rolls about 36k px over the clock on emery
  (49k on gabbro), and 21 against 30 moves only twice that. By eye, 12 segments
  (0.44 px error) draws ragged diagonals and a speckled arc, 16 (0.30 px) is
  borderline, and 21 or 24 cannot be told from 30.
- **One segment per stem draws cleaner hands.** Each extra vertex on a straight
  edge rounds independently, and the drawn weight jumps where neighbours round
  apart; a single segment gives an even line. The minute stem change moves 21k
  px over the clock on emery (25k on gabbro), the hour stem 16k (20k).
- **Rounding ties make axis-aligned tips lopsided.** When a hand lies along an
  axis its centerline sits on whole pixels, and an even stroke width puts both
  polygon edges exactly on .5. `vec2_to_gpoint` rounds halves away from zero,
  which on screen is always down and right, so one edge keeps its row and the
  other gains one: a one-sided jog at 03:00, 06:00, 09:00, 12:00. The new rule
  hits this at the swell's end, a sample whose width is exactly the body; the
  old sampling hits it at the tip once the body is 12 px. **Fix, in `main.c`:**
  ties on outline vertices round toward the centerline. Symmetric by
  construction; it changes 8-20 minutes over the clock per board and width
  (60-140 px), and the axis-aligned tips draw clean and symmetric.
- **The 1 px floor is real.** At 0.33 px spacing (45 hour-stem segments, the
  spacing the tip studies in 5.6 were drawn at) the rounded outline runs
  backwards on 257 of 720 minutes and draws stray pixels at the tip. The short
  outline segments also land at horizontal, vertical or 45 degrees and skip
  antialiasing, so those tips looked crisper than the watch would draw them.
  At the rule's spacing there are no backward edges on either board.

The connector stays sampled uniformly in the Hermite parameter, which bunches
samples where the curvature is highest (arc-length spacing would be 7.6 times
worse). The polygon tangent, the bisector of the adjacent chords, against a
near-exact tangent: 9 pixels changed over five positions at shipped widths, 35
at triple widths; kept.

## 7. Cost and code structure

Per rebuild on emery (`check_c_build.py`): **107 square roots, 321 divisions
inside them** (202 and 606 with the old sampling and solver). The geometry is
rebuilt on every draw rather than cached: a draw comes once a minute (minute
ticks only), and a cache with its keys and two rebuild paths cost more code
than the rebuild costs time. All storage is static (about 1 KB, sized for the
largest sample count), including the `GPath`, which is public and only points
at the polygon array, so nothing is allocated.

- `square_root_float`'s three Newton steps reach float precision (8.9e-8
  relative); two would be 13 times too coarse, four gain nothing.
- About 48 square roots could be saved by caching segment directions for the
  polygon tangents (bit-identical output). Not done: it would make the tangent
  function valid only after the arc-length pass, against the file's convention
  of self-contained functions. One of that function's guards is load-bearing:
  the incoming and outgoing directions cancel exactly once a cycle, at 12:00 on
  the pivot sample.
- A critical review for minimalism and robustness (an independent reader and
  a full read, December 2026) found no geometry bug: overlap, opposition and
  every corner of both watches' settings ranges build without a solver
  fallback, an invalid number or a segment shorter than 0.015 px. It removed
  guards that cannot fire, the drawing calls that repeat the context's
  defaults, the outline and core compile switches, and the one-argument-per-
  line formatting: `main.c` went from 2641 lines to 734. Everything except the
  solver and pivot rewrite draws identically over all 720 minutes at the
  defaults, wider minute tips and the settings corners on both watches. The
  debug time controls stay, compiled only when `CALLIGRAPHY_DEBUG_TIME` is
  uncommented at the top of `main.c`, after switching the project to a
  watchapp (watchfaces get no buttons). The build has no way to tell a
  watchface from a watchapp, so this is a convention, not a check.

## 8. Settings

**In `main.c`**, set from a Clay page on the phone (`src/pkjs`), kept on the
watch, and pulled into range on arrival. The page groups them by hand, minute
hand first, since the hour hand's length is a share of it; every setting is a
slider:

| page | setting | emery | gabbro | step |
| --- | --- | --- | --- | --- |
| Minute hand: Length (%) | share of the face radius | 80-95, default 90 | same | 1 |
| Minute hand: Tip width (px) | the minute tip | 1-5, default 1 | 1-6, default 1 | 0.5 |
| Hour hand: Length (%) | share of the minute hand | 60-80, default 67 | same | 1 |
| Hour hand: Width (px) | the stroke weight (the hour body) | 5-15, default 6 | 6-20, default 8 | 1 |
| Colors: Stroke | the hands | any of the 64, default white | same | - |
| Colors: Background | the face | any of the 64, default black | same | - |

The tip slider's half pixels reach the watch as tenths of a pixel, which is how
Clay sends a fractional step and how the watch stores the tip.
The colors are picked from all 64 laid out as interlocking hexagons, after the
SDK's color map: the layout is Clay's half-hexagon grid, and a page script
clips Clay's square swatches into hexagons (Clay internals; a Clay that renames
them leaves working squares). The page sends 0xRRGGBB, the watch keeps GColor8
and paints the background before the stroke, so the antialiased edges blend
into whatever color is under them. The firmware's blend works per channel,
a third or two thirds of the way rounded to the four levels (`round((s + 2d) /
3)`): channels three levels apart get two shades between them, two levels apart
one, one level apart none. A pair with every channel at most one level apart
therefore cannot be antialiased at all, and draws hard edges. The page does
not guard against it: such pairs are so low in contrast that the hard edges do
not show, so the choice is left to the user (equal colors draw an empty face;
Reset undoes it). Shades borrowed across channels can be off-hue (orange on
navy edges in purple and crimson); that is the 64-color palette. The harness's draw passes take
other colors (`REPLAY_STROKE`, `REPLAY_BACKGROUND`) for studies like this.

A "Reset to defaults" button puts every slider back to its default for the
watch being configured; Save then sends them like any other change. The
settings stay phone-generated (Clay, a data: page) rather than a bundled
`configPage`, since that is read once per app and would lose the per-watch
ranges, and the phone prefers it over the script when one is declared.

Stem lengths stay fixed and are not exposed; their value is to be revisited.

Quick View (the timeline peek on emery) covers the lower part of the face and
the stroke is drawn underneath it, unchanged: that overlap is more consistent
with the design than shrinking the face into the uncovered area.

The page is `@rebble/clay` (the maintained fork; the original `pebble-clay`
has no gabbro build). Clay keeps one saved set per phone, shared by every
watch, so the page pulls the saved weight and minute tip into the configured
watch's range before it opens; every setting reaches the watch as a 32-bit
integer. It is generated on the phone with everything inline and
its result reaches the watch by AppMessage, so the app declares no permissions
(`usesPermissions: []`) and only the `configurable` capability, with
`manifestVersion: 2` stated: the phone app ignores the permission list of a
build below version 2 and treats it as legacy. Checked against the PebbleOS SDK
and the phone app's source:
- **Permissions.** Under version 2 with no permissions, opening the inline
  settings page, AppMessage both ways, the watch info and the account and
  watch tokens need none, and the app shows "This app doesn't use any
  permissions". The SDK warns on every build that no permissions are declared;
  for this app that is expected.
- **The OS calls.** `PBL_PLATFORM_GABBRO` and `PBL_PLATFORM_EMERY` are the
  SDK's macros. Every OS call the watchface makes is exported for both
  watches, none deprecated. `GPath` is public, its layout frozen, and it only
  points at the caller's points, so a static `GPath` whose `num_points` is set
  per build is supported.
  `app_message_open(128, 64)` is within limits.
- **The drawing code** (fill, outline, lines, trigonometry) is the same as the
  copy in `tools/preview/vendor/pebbleos`, apart from two type widenings this
  watchface never reaches.
- **The build** is CloudPebble's, which supplies its own build script, so the
  repository carries none. The SDK there (4.44) compiles apps as C99 with
  `-Wall -Wextra -Werror`, and `main.c` builds clean for both watches;
  `PBL_PLATFORM_GABBRO` is defined for gabbro.

- **Hand lengths.** Convention (Esslinger's clock-hand guide; Quill & Pad on the
  Rolex Explorer I 36 mm): the minute hand reaches the minute track, the hour
  hand stops short of the hour markers. Aftermarket wristwatch hand sets give
  hour / minute of 0.67, 0.68 and 0.78, with minute hands 0.81-0.88 of a 28.5 mm
  dial's radius. No authoritative ratio and no legibility study was found. The
  hour hand is set as a share of the minute hand because the look at the pivot
  depends on that proportion (5.4) and the stem budget limits it (0.48-1.33 with
  today's stems). Defaults equal today's 0.60 and 0.90 of R. Shown as percent.
- **Stroke weight.** Separate pixel ranges and defaults per watch rather than
  one scaled value; gabbro's default 8 is emery's 6 scaled by the face (7.8).
  Rendered across both ranges (A11): clean throughout; from about 12 px on
  emery (13-16 on gabbro) the notch at the pivot fills into a solid wedge
  between about 10 and 25 degrees apart (5.5); bodies under 5-6 px often square
  the hour tip's corner (5.6).
- **Minute tip.** Rendered to 5 px on emery and 6 on gabbro (A11): above about
  1.5 px the minute hand loses its hairline and reads as a line of even weight;
  at 4 px and up the whole stroke is visibly heavier. It may not exceed the
  stroke weight, or the taper runs backwards.
- **Stems.** `3/5 <= r_m / r_h <= 5/3` (4.5).

## 9. Open

- The settings page has not been built or tried with the SDK, in the emulator
  or on a phone.
- Revisit the fixed stem lengths.
- The minute end: tune the release length; a slanted cut, or prongs from 5 px
  up, as alternatives (5.7).
- Whether the solid wedge at the pivot at heavy weights is wanted (5.5, 8).
- An emulator regression fixture: the ten captures need re-uploading.
- The current `main.c` has not yet been built with the Pebble SDK or run in the
  emulator.

## Appendix. Study specifications

Enough to rebuild each study on the harness: `extract.build` compiles `main.c`
with `#define` overrides or text patches, `raster.gather` draws it with the
firmware rasterizer, and `polygon.py` with `raster.render_polygons` draws a width
profile built in Python. Face, clock and stem configurations as in section 2.

**A0. Through the centre (September).** Branch
`claude/pebble-watchface-pivot-design-n09sew`, `design/pivot_study.py`. A
Python port of the then-shipped construction (guide point, 4x4 bending solve,
two-piece Hermite) and the alternatives in 4.3's first row. The swing is
`P(u) = u ray(psi(u))`, a signed radius `u` running from the hour tip through 0
to minus the minute length, with the turn spread by a smoothstep over
`abs(u) < h`. Measure: closest approach of the centerline to the centre over the
clock and at 12:00, 12:01, 12:05, 12:10, 12:15, 12:20, 12:25, 06:00. The
then-shipped rule peaked at 13.1 px (d = 74.5) and was more than 10 px off the
centre on 324 of 720 minutes. That branch's candidate codes (C0, C1, D1 and so
on) are unrelated to the ones used here.

**A1. Placed-pivot rules, rounds 1-2.** The Python port with the pivot rule
swappable, each connector half sampled at 96 points. Per position: swerve past
the chord (gate 0.05 px); sign changes of k above 2% of the peak; dip of `|k|`
between its flanking peaks as a fraction of the shallower (gate 0.02; peak
`|k|` under 1e-3 or a bow under 0.5 px counts as straight); whether the peak is
at the pivot; minimum radius; depth; inside the triangle; solver fallbacks;
headroom = depth / arc-apex ceiling (where the ceiling exceeds 2 px). Tightness
measures skip d within 20 degrees of overlap. The single-peak limit was bisected
out of the solver at 5-degree steps.

**A2. Prescribed curvature, round 3.** F1: `k = (Omega / L) t^m (1-t)^n`
normalized, with Omega = 180 - d, the peak position from the chord direction,
L from its length, m + n from the depth (integrated with a fine sub-grid over
+-8 sigma of the peak). F2-F5: a symmetric hump between straight radial runs
ending a distance `e` from the centre, depth
`s = e [cos(d/2) - 2 sin(d/2) sigma / g]` with g and sigma the chord and sagitta
of the unit hump. F6: the taper chosen as the smoothest that reaches D1's depth.
A1: tangent lengths `min(r_h, e)`, `min(r_m, e)`, hump skewed to join them.

**A3. Construction and curvature sheets.** The constructions at 12:00, 01:05,
12:07, 12:12, 03:00, 10:10, 03:49, zooms at 12:01-12:08; signed k against arc
length, 400 samples.

**A4. Connector families (table in 4.4).** C0, C1, D1, F1, and F2-F4 at D1's
depth, over the clock in six stem configurations: worst reverse turn, k at the
junctions as a fraction of the peak, share of positions where k changes sign,
depth at overlap and at quadrature. F1 sampled rather than swept.

**A5. D1's worst case and the stem budget.** For `r_m / r_h` from 1.00 to 2.50,
the worst position over the clock at moderate stems and at the largest that fit
(hands 0.60 / 0.90 R, stems ending no further than 95% up the hand), 120
curvature samples, with F6 at the same depth for the pixel gap; a grid over
(r_h, r_m) for swerve, dip and reverse turn.

**A6. Width workshop.** One change per run via overrides or patches, drawn by
the firmware rasterizer and priced in pixels at 12:00-12:05, 12:07, 12:12, 03:00
and 10:10: waist term (as shipped, deleted, retuned); `PRESSURE_VARIATION` 0 /
0.20 / 1.0 / 2.0 / 2.0 centred on the pivot; easings and holding the body to 40%
/ 70% of the hour side; the bisector tangent against a tangent from a 4x denser
curve, at 1x and 3x widths.

**A7. Width profiles as data.** Widths per sample on `main.c`'s centerline,
domain from the end of the swell (u = 0) to the minute tip (u = 1), priced over
the clock by kind of change. Columns shown: as a watchface, 01:13, 03:00, 10:10,
08:20, 12:33, 06:00; hands closing, 12:00, 07:38, 10:55, 09:50, 12:02.
Curvature from a dense centerline (16 / 180 / 16 segments) as turn per arc,
taking the sharpest value in each sample's interval. Variants as in 5.3-5.6.
Asymmetry about the centerline: a split k in [-1, 1] per sample with the
+normal edge at `pw (1 + k) / 2`; outside of the bend `k = -k0 g(s) turn / pi`
(g fading from the pivot to the connector's ends), spine `k = k0`, screen
`k = k0 (n . L)` with L toward lower right, k0 = 0.5 and 1. Hand-length and
thickness runs compiled `main.c` with the length, width and swell constants
overridden. Swell and tip runs used 45 hour-stem segments and crops of the hour
tip for 10:10 and 03:00. Square corners: a horizontal run of 2+ px directly
meeting a vertical one in the rounded tip outline, over the 659 minutes with the
hands more than 15 degrees apart. Fold: half the polygon width against the dense
turning radius; holes are black pixels at least 1 px inside the polygon.
Overlap defects: non-white pixels where the polygon's winding has magnitude 2 or
more, and the same with the two halves drawn as separate paths.

**A8. Hand-length research.** Sources: Esslinger, "How to determine what clock
hand size to use"; Quill & Pad, "The secret to good watch design: the art of
proportion" (2023-12-02); Tutkit, "Watch design: designing the dial"; Facer
community, "Hands sizes ratio"; Klockit clock hands; hand sets from Lucius
Atelier (sword, hour / minute / second 8 / 12 / 12.5 mm) and namokiMODS
(pitched dauphine 8.5 / 12.5 / 12.5, MarineMaster style 9 / 11.5 / 12.5).

**A9. Sampling.** `main.c` compiled with 1-segment stems and N connector
segments; stem samples inserted in Python along the straight stems (checked
pixel-identical to `main.c` at today's counts, 720 of 720 minutes on both
boards). Profile tip 1/2, swell 1/3, quadratic; bodies 6 and 12 px; emery and
gabbro. Variants: 45 / 30 / 10 and 8 / 30 / 10 uniform; derived stems with
connector 12, 16, 21, 24, 30. Measures over the clock: worst distance of the
float centerline and edges from a dense reference (connector 240, stems at 0.1
and 0.25 px), edges only where the hands are more than 30 degrees apart (45 at
12 px) to avoid the fold; closest approach to the centre for d <= 15 against
the reference; backward edges of the rounded outline against the centerline's
direction; pixels against both uniform variants by kind; the noise floor as
connector N against N +- 1. Rounding ties: polygon vertices with a fractional
part within 1e-4 of .5 rounded to the integer nearer their centerline sample,
against plain rounding over the clock. Crops: hour tip at 7x (10:10, 03:00, 07:20, 01:50,
05:25), centre at 4x (12:01, 12:02, 12:04, 07:38, 10:10), minute stem at 6x
(10:10, 01:13, 08:20, 05:37, 11:47), hour tip with and without the tie rule
(03:00, 06:00, 09:00, 12:00, 10:10).

**A10. Minute end.** `main.c`'s centerline at weight 6 (emery) and 8 (gabbro),
minute tip t = 1, 3, 5 (6 on gabbro); widths and polygon in Python: the point
(collapse), a flat cut (no collapse), the flat cut with a smoothstep release
over the last t / 3 of arc (release samples at 1 px spacing), and pronged ends
built in the stroke's frame at the tip over t of arc (two prongs: across +1,
0.4, 0, -0.45, -1 at depths 0.35, 0, 0.85, 0.15, 0.55 of t; three prongs: across
+1 to -1 in sixths at depths 0.55, 0, 0.8, 0.1, 0.75, 0.25, 0.9), the core
ending at the prongs' base. Crops at 6x and 2x around the minute tip at 10:10,
01:50, 03:00, 07:20, 05:37.

**A11. Settings ranges.** `main.c` compiled with `HOUR_BODY_WIDTH` 5, 6, 8, 10,
12, 15 (emery) and 6, 8, 10, 13, 16, 20 (gabbro), and with `MINUTE_TIP_WIDTH` 1
to 5 (emery, weight 6) and 1 to 6 (gabbro, weight 8): the face at 1:1 at 10:10
and 01:50, the centre at 3x at 12:04 and 10:10.
