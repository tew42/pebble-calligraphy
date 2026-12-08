#include <pebble.h>

/*
 * Calligraphy: A minimalist calligraphic analog watchface for Pebble
 *
 * Design & Implementation: Thomas Winkler
 * Acknowledgment: Lell ("Minimal" watchface)
 * Assisted by: GPT-5.6 Sol
 *
 * This watchface represents the hour and minute hands as a single
 * continuous calligraphic stroke. Radial sections at both ends are
 * joined by a dynamically shaped minimum-bending spline, with the
 * stroke width varying along its arc length.
 *
 * The visual concept was inspired by "Minimal", a watchface for
 * earlier-generation Pebble watches by Lell. This implementation,
 * including its spline geometry, pivot shaping, width profile, and
 * polygonal stroke construction, was developed independently.
 *
 * This is an independent application for the Pebble platform.
 *
 * The design and the studies behind every number here are in
 * docs/stroke-design.md on the tools branch.
 */

/* Development only: UP and DOWN step the time by a minute and an hour.
   Watchfaces get no buttons, so switch the project to a watchapp before
   enabling this, and back before releasing; it is off for every other build. */
/* #define CALLIGRAPHY_DEBUG_TIME */

/* --- Design --------------------------------------------------------------- */

/* The straight radial stems: the outer share of each hand. */
#define HOUR_STEM_RATIO 0.25f
#define MINUTE_STEM_RATIO 0.4f

/* The hour tip is HOUR_TIP_RATIO of the stroke weight (the body) and swells
   to it over HOUR_SWELL_RATIO * body of arc, so the tip is one shape at every
   weight.  The minute end mirrors it: the taper reaches the minute tip, then
   over MINUTE_RELEASE_RATIO * tip of arc the stroke closes to a point.  A
   1 px minute tip has no fill left to close, and no release. */
#define HOUR_TIP_RATIO 0.5f
#define HOUR_SWELL_RATIO (1.0f / 3.0f)
#define MINUTE_RELEASE_RATIO (1.0f / 3.0f)

/* The fill is drawn this much narrower than the stroke; the 1 px antialiased
   outline drawn around it puts the pixel back. */
#define OUTLINE_WIDTH_COMPENSATION 1.0f

/* Sampling: each piece of the stroke gets the fewest segments that keep the
   drawn edge within EDGE_TOLERANCE of the true edge, with samples no closer
   than MINIMUM_SAMPLE_SPACING (closer ones round onto the same pixels and the
   outline draws stray spurs):
     hour swell, minute release   ceil(length / MINIMUM_SAMPLE_SPACING)
     rest of each stem            1
     connector                    ceil(sqrt(CONNECTOR_ERROR_COEFFICIENT *
                                  radius / EDGE_TOLERANCE)): 21 on emery,
                                  24 on gabbro */
#define EDGE_TOLERANCE 0.25f
#define MINIMUM_SAMPLE_SPACING 1.0f
#define CONNECTOR_ERROR_COEFFICIENT 1.04f

#define STEM_DENSE_SEGMENTS_MAX 8
#define CONNECTOR_SEGMENTS_MIN 4
#define CONNECTOR_SEGMENTS_MAX 32

/* Hour tip, swell, rest of the hour stem, connector, rest of the minute
   stem, release. */
#define CENTERLINE_CAPACITY \
  (1 + STEM_DENSE_SEGMENTS_MAX + 1 + CONNECTOR_SEGMENTS_MAX + 1 + STEM_DENSE_SEGMENTS_MAX)

#define VECTOR_EPSILON 0.0001f
#define ROUNDING_TIE_TOLERANCE 0.0001f

/* --- Settings ------------------------------------------------------------- */

/* Set from the phone (src/pkjs/config.js, which repeats these ranges).
   The stroke weight (the hour hand's width) is whole pixels with a range and
   default per watch; the minute tip is tenths of a pixel, as the page's
   half-pixel slider sends it; hand lengths are percent: the minute hand of the
   face radius, the hour hand of the minute hand. The two colors are any of the
   64, kept as GColor8. */
#define SETTINGS_VERSION 3

#if defined(PBL_PLATFORM_GABBRO)
#define STROKE_WEIGHT_DEFAULT 8
#define STROKE_WEIGHT_MIN 6
#define STROKE_WEIGHT_MAX 20
#define MINUTE_TIP_TENTHS_MAX 60
#else
#define STROKE_WEIGHT_DEFAULT 6
#define STROKE_WEIGHT_MIN 5
#define STROKE_WEIGHT_MAX 15
#define MINUTE_TIP_TENTHS_MAX 50
#endif

#define MINUTE_TIP_TENTHS_DEFAULT 10
#define MINUTE_TIP_TENTHS_MIN 10

#define MINUTE_LENGTH_PERCENT_DEFAULT 90
#define MINUTE_LENGTH_PERCENT_MIN 80
#define MINUTE_LENGTH_PERCENT_MAX 95

#define HOUR_LENGTH_PERCENT_DEFAULT 67
#define HOUR_LENGTH_PERCENT_MIN 60
#define HOUR_LENGTH_PERCENT_MAX 80

#define BACKGROUND_COLOR_DEFAULT GColorBlackARGB8
#define STROKE_COLOR_DEFAULT GColorWhiteARGB8

typedef struct {
  uint8_t version;
  uint8_t stroke_weight;
  uint8_t minute_tip_tenths;
  uint8_t minute_length_percent;
  uint8_t hour_length_percent;
  uint8_t background_argb;
  uint8_t stroke_argb;
} Settings;

static Settings s_settings = {
  .version = SETTINGS_VERSION,
  .stroke_weight = STROKE_WEIGHT_DEFAULT,
  .minute_tip_tenths = MINUTE_TIP_TENTHS_DEFAULT,
  .minute_length_percent = MINUTE_LENGTH_PERCENT_DEFAULT,
  .hour_length_percent = HOUR_LENGTH_PERCENT_DEFAULT,
  .background_argb = BACKGROUND_COLOR_DEFAULT,
  .stroke_argb = STROKE_COLOR_DEFAULT,
};

static float stroke_weight(void) { return (float)s_settings.stroke_weight; }
static float minute_tip_width(void) { return (float)s_settings.minute_tip_tenths / 10.0f; }
static float minute_length_ratio(void) { return 0.01f * (float)s_settings.minute_length_percent; }

static float hour_length_ratio(void) {
  return minute_length_ratio() * 0.01f * (float)s_settings.hour_length_percent;
}

static float hour_swell_length(void) { return HOUR_SWELL_RATIO * stroke_weight(); }

static float minute_release_length(void) {
  return minute_tip_width() > OUTLINE_WIDTH_COMPENSATION + VECTOR_EPSILON
             ? MINUTE_RELEASE_RATIO * minute_tip_width()
             : 0.0f;
}

/* --- Geometry state ------------------------------------------------------- */

typedef struct {
  float x;
  float y;
} Vec2;

static Vec2 s_centerline[CENTERLINE_CAPACITY];
static float s_cumulative_length[CENTERLINE_CAPACITY];
static int s_point_count;

/* The stroke outline: out along one side of the centerline and back along the
   other.  GPath is public and only points at the array, so it can be static;
   its point count is set when the stroke is built. */
static GPoint s_polygon_points[CENTERLINE_CAPACITY * 2];
static GPath s_stroke_path = {.points = s_polygon_points};

/* --- Math ----------------------------------------------------------------- */

static float clamp_float(float value, float minimum, float maximum) {
  return value < minimum ? minimum : (value > maximum ? maximum : value);
}

static int clamp_int(int value, int minimum, int maximum) {
  return value < minimum ? minimum : (value > maximum ? maximum : value);
}

static float absolute_float(float value) { return value < 0.0f ? -value : value; }

/* The smallest integer not below a non-negative value. */
static int ceiling_count(float value) {
  int count = (int)value;
  if ((float)count < value) {
    ++count;
  }
  return count;
}

/* An exponent-halving estimate and three Newton steps, which reach float
   precision; no dependence on a hardware or library square root. */
static float square_root_float(float value) {
  if (value <= 0.0f) {
    return 0.0f;
  }
  union {
    float value;
    uint32_t bits;
  } estimate = {.value = value};
  estimate.bits = (estimate.bits >> 1) + 0x1FC00000u;
  for (int iteration = 0; iteration < 3; ++iteration) {
    estimate.value = 0.5f * (estimate.value + value / estimate.value);
  }
  return estimate.value;
}

static float interpolate_float(float a, float b, float amount) { return a + (b - a) * amount; }

static float smooth_unit(float value) {
  const float position = clamp_float(value, 0.0f, 1.0f);
  return position * position * (3.0f - 2.0f * position);
}

static Vec2 make_vec2(float x, float y) { return (Vec2){.x = x, .y = y}; }
static Vec2 add_vec2(Vec2 a, Vec2 b) { return make_vec2(a.x + b.x, a.y + b.y); }
static Vec2 subtract_vec2(Vec2 a, Vec2 b) { return make_vec2(a.x - b.x, a.y - b.y); }
static Vec2 multiply_vec2(Vec2 v, float amount) { return make_vec2(v.x * amount, v.y * amount); }
static float dot_vec2(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
static float length_vec2(Vec2 v) { return square_root_float(v.x * v.x + v.y * v.y); }
static float distance_between(Vec2 a, Vec2 b) { return length_vec2(subtract_vec2(b, a)); }

static Vec2 interpolate_vec2(Vec2 a, Vec2 b, float amount) {
  return make_vec2(interpolate_float(a.x, b.x, amount), interpolate_float(a.y, b.y, amount));
}

static Vec2 normalize_vec2(Vec2 v) {
  const float length = length_vec2(v);
  if (length < VECTOR_EPSILON) {
    return make_vec2(0.0f, -1.0f);
  }
  return multiply_vec2(v, 1.0f / length);
}

static Vec2 direction_between(Vec2 from, Vec2 to) {
  return normalize_vec2(subtract_vec2(to, from));
}

static int16_t round_coordinate(float value) {
  return value >= 0.0f ? (int16_t)(value + 0.5f) : (int16_t)(value - 0.5f);
}

static GPoint vec2_to_gpoint(Vec2 point) {
  return GPoint(round_coordinate(point.x), round_coordinate(point.y));
}

/* Rounds like round_coordinate, except that a value halfway between two pixels
   goes to the one nearer `reference`.  The outline rounds toward the
   centerline: when a hand lies along an axis its centerline sits on whole
   pixels, an even width puts both edges exactly on .5, and rounding half away
   from zero would move both edges the same way, one pixel heavier on one
   side. */
static int16_t round_coordinate_toward(float value, float reference) {
  const int16_t nearest = round_coordinate(value);
  const float offset = value - (float)nearest;
  if (absolute_float(absolute_float(offset) - 0.5f) >= ROUNDING_TIE_TOLERANCE) {
    return nearest;
  }
  const int16_t other = offset > 0.0f ? (int16_t)(nearest + 1) : (int16_t)(nearest - 1);
  return absolute_float((float)other - reference) < absolute_float((float)nearest - reference)
             ? other
             : nearest;
}

static GPoint vec2_to_gpoint_toward(Vec2 point, Vec2 reference) {
  return GPoint(round_coordinate_toward(point.x, reference.x),
                round_coordinate_toward(point.y, reference.y));
}

/* --- Clock ---------------------------------------------------------------- */

static Vec2 point_on_clock(Vec2 center, int32_t angle, float length) {
  const float coordinate_scale = length / (float)TRIG_MAX_RATIO;
  return make_vec2(center.x + (float)sin_lookup(angle) * coordinate_scale,
                   center.y - (float)cos_lookup(angle) * coordinate_scale);
}

/* --- Pivot ---------------------------------------------------------------- */

/*
 * The pivot sits on the hands' angle bisector, at
 *
 *   s = min(r_h, r_m) * cos(d/2) * sin(d/2) / (1 + sin(d/2))
 *
 * where d is the angle between the hands and r_h, r_m are the radii at which
 * the two straight stems end.
 *
 * Both stem tangent lines are radial, so they always meet at the watch centre
 * and the connector is always a rounded corner of the triangle (A, centre, B).
 * The deepest such rounding is a circular arc tangent to both radial lines,
 * and the circle tangent to one of them at radius r, centred on the bisector,
 * crosses the bisector at r * cos(d/2) / (1 + sin(d/2)).  Tangency to both
 * radials at unequal radii is impossible, so the shorter stem governs and that
 * expression is a ceiling on how far out the pivot can sit before the
 * curvature flattens at the pivot instead of peaking there.
 *
 * The sin(d/2) factor spends that ceiling according to how open the hands are.
 * It goes to zero at overlap, where the connector has to fold through the true
 * centre, and approaches the full ceiling near opposition, where the connector
 * is nearly straight and the ceiling itself has collapsed.
 *
 * Since |u_h + u_m| = 2 cos(d/2) for the unit radials u_h, u_m, the offset
 * along their sum is s / (2 cos(d/2)): only sin(d/2) remains, the rule needs
 * nothing but a square root, and at opposition the sum itself vanishes.
 */
static Vec2 calculate_pivot_point(Vec2 center, Vec2 hour_radial, Vec2 minute_radial,
                                  float hour_radius, float minute_radius) {
  const float sine_half_angle =
      square_root_float(0.5f * (1.0f - dot_vec2(hour_radial, minute_radial)));
  const float radius = hour_radius < minute_radius ? hour_radius : minute_radius;
  return add_vec2(center, multiply_vec2(add_vec2(hour_radial, minute_radial),
                                        radius * sine_half_angle /
                                            (2.0f * (1.0f + sine_half_angle))));
}

/* --- Connector tangents --------------------------------------------------- */

/*
 * The connector is two cubic Hermite pieces, stem end -> pivot -> stem end,
 * with the tangents that minimise their summed bending energy.  The end
 * tangents keep the stems' directions, h (into the hour stem's end) and m (out
 * of the minute stem's start); their magnitudes a, b and the pivot tangent G
 * are free.  With D1, D2 the pieces' chords and L1, L2 their spans, the
 * minimum is where
 *
 *   a = 1.5 (h.D1)/L1 - 0.5 (h.G),      b = 1.5 (m.D2)/L2 - 0.5 (m.G),
 *
 *   [(8/L1 + 8/L2) I - 2 h h^T/L1 - 2 m m^T/L2] G
 *       = (12 D1 - 6 h (h.D1))/L1^2 + (12 D2 - 6 m (m.D2))/L2^2.
 *
 * The 2x2 matrix's eigenvalues are at least 6/L1 + 6/L2, so it always solves.
 */
static void calculate_connector_tangents(Vec2 hour_connector_point, Vec2 pivot_point,
                                         Vec2 minute_connector_point, Vec2 hour_radial_in,
                                         Vec2 minute_radial_out, float hour_span,
                                         float minute_span, Vec2 *hour_tangent,
                                         Vec2 *pivot_tangent, Vec2 *minute_tangent) {
  const Vec2 h = hour_radial_in;
  const Vec2 m = minute_radial_out;
  const Vec2 hour_chord = subtract_vec2(pivot_point, hour_connector_point);
  const Vec2 minute_chord = subtract_vec2(minute_connector_point, pivot_point);
  const float hour_inverse = 1.0f / hour_span;
  const float minute_inverse = 1.0f / minute_span;
  const float hour_along = dot_vec2(h, hour_chord);
  const float minute_along = dot_vec2(m, minute_chord);

  const float diagonal = 8.0f * (hour_inverse + minute_inverse);
  const float a00 = diagonal - 2.0f * (h.x * h.x * hour_inverse + m.x * m.x * minute_inverse);
  const float a01 = -2.0f * (h.x * h.y * hour_inverse + m.x * m.y * minute_inverse);
  const float a11 = diagonal - 2.0f * (h.y * h.y * hour_inverse + m.y * m.y * minute_inverse);
  const Vec2 rhs = add_vec2(
      multiply_vec2(subtract_vec2(multiply_vec2(hour_chord, 12.0f),
                                  multiply_vec2(h, 6.0f * hour_along)),
                    hour_inverse * hour_inverse),
      multiply_vec2(subtract_vec2(multiply_vec2(minute_chord, 12.0f),
                                  multiply_vec2(m, 6.0f * minute_along)),
                    minute_inverse * minute_inverse));
  const float inverse_determinant = 1.0f / (a00 * a11 - a01 * a01);
  const Vec2 g = make_vec2((a11 * rhs.x - a01 * rhs.y) * inverse_determinant,
                           (a00 * rhs.y - a01 * rhs.x) * inverse_determinant);

  *pivot_tangent = g;
  *hour_tangent = multiply_vec2(h, 1.5f * hour_along * hour_inverse - 0.5f * dot_vec2(h, g));
  *minute_tangent =
      multiply_vec2(m, 1.5f * minute_along * minute_inverse - 0.5f * dot_vec2(m, g));
}

/* --- Centerline ----------------------------------------------------------- */

static Vec2 cubic_hermite(Vec2 start_point, Vec2 end_point, Vec2 start_tangent,
                          Vec2 end_tangent, float parameter_length, float amount) {
  const float t = clamp_float(amount, 0.0f, 1.0f);
  const float t_squared = t * t;
  const float t_cubed = t_squared * t;
  const float h00 = 2.0f * t_cubed - 3.0f * t_squared + 1.0f;
  const float h10 = t_cubed - 2.0f * t_squared + t;
  const float h01 = -2.0f * t_cubed + 3.0f * t_squared;
  const float h11 = t_cubed - t_squared;
  return make_vec2(h00 * start_point.x + h10 * parameter_length * start_tangent.x +
                       h01 * end_point.x + h11 * parameter_length * end_tangent.x,
                   h00 * start_point.y + h10 * parameter_length * start_tangent.y +
                       h01 * end_point.y + h11 * parameter_length * end_tangent.y);
}

static void sample_hermite_piece(int first_index, int last_index, Vec2 start_point,
                                 Vec2 end_point, Vec2 start_tangent, Vec2 end_tangent,
                                 float parameter_length) {
  const float inverse_segment_count = 1.0f / (float)(last_index - first_index);
  for (int index = first_index; index <= last_index; ++index) {
    s_centerline[index] =
        cubic_hermite(start_point, end_point, start_tangent, end_tangent, parameter_length,
                      (float)(index - first_index) * inverse_segment_count);
  }
}

/* A straight stem from `from` to `to`, written from `first_index` on: samples
   about MINIMUM_SAMPLE_SPACING apart over `dense_length` of arc at one end
   (the `from` end when `dense_at_from`), where the width changes fast, and one
   segment over the rest.  Returns the index of `to`. */
static int sample_stem(int first_index, Vec2 from, Vec2 to, float dense_length,
                       bool dense_at_from) {
  const float length = distance_between(from, to);
  if (dense_length > length) {
    dense_length = length;
  }
  const int dense_segments =
      dense_length > 0.0f
          ? clamp_int(ceiling_count(dense_length / MINIMUM_SAMPLE_SPACING), 1,
                      STEM_DENSE_SEGMENTS_MAX)
          : 0;

  int index = first_index;
  s_centerline[index] = from;
  for (int step = 1; step <= dense_segments; ++step) {
    /* Arc from `from`: the dense samples, at whichever end. */
    const float arc = dense_at_from
                          ? dense_length * (float)step / (float)dense_segments
                          : length - dense_length * (float)(dense_segments - step + 1) /
                                         (float)dense_segments;
    if (arc >= length - VECTOR_EPSILON) {
      break;
    }
    s_centerline[++index] = interpolate_vec2(from, to, arc / length);
  }
  s_centerline[++index] = to;
  return index;
}

/* Builds the centerline for the given hand angles into s_centerline and
   s_point_count; returns the index of the pivot sample. */
static int build_centerline(Vec2 center, float radius, int32_t hour_angle,
                            int32_t minute_angle) {
  const float hour_length = radius * hour_length_ratio();
  const float minute_length = radius * minute_length_ratio();
  const Vec2 hour_point = point_on_clock(center, hour_angle, hour_length);
  const Vec2 minute_point = point_on_clock(center, minute_angle, minute_length);
  const Vec2 hour_radial_out = direction_between(center, hour_point);
  const Vec2 minute_radial_out = direction_between(center, minute_point);
  const Vec2 hour_radial_in = multiply_vec2(hour_radial_out, -1.0f);
  const Vec2 hour_connector_point =
      add_vec2(hour_point, multiply_vec2(hour_radial_in, hour_length * HOUR_STEM_RATIO));
  const Vec2 minute_connector_point = subtract_vec2(
      minute_point, multiply_vec2(minute_radial_out, minute_length * MINUTE_STEM_RATIO));

  /* Placed from where the stems end, not where the hands end. */
  const Vec2 pivot_point =
      calculate_pivot_point(center, hour_radial_out, minute_radial_out,
                            hour_length * (1.0f - HOUR_STEM_RATIO),
                            minute_length * (1.0f - MINUTE_STEM_RATIO));

  const int connector_segments = clamp_int(
      ceiling_count(square_root_float(CONNECTOR_ERROR_COEFFICIENT * radius / EDGE_TOLERANCE)),
      CONNECTOR_SEGMENTS_MIN, CONNECTOR_SEGMENTS_MAX);
  const int connector_first =
      sample_stem(0, hour_point, hour_connector_point, hour_swell_length(), true);
  const int connector_last = connector_first + connector_segments;

  /* The pivot sample is placed in proportion to the two pieces' spans, at
     least two segments from either stem. */
  const float hour_span = distance_between(hour_connector_point, pivot_point);
  const float minute_span = distance_between(pivot_point, minute_connector_point);
  const int pivot_index =
      clamp_int(connector_first +
                    (int)(connector_segments * (hour_span / (hour_span + minute_span)) + 0.5f),
                connector_first + 2, connector_last - 2);

  Vec2 hour_tangent, pivot_tangent, minute_tangent;
  calculate_connector_tangents(hour_connector_point, pivot_point, minute_connector_point,
                               hour_radial_in, minute_radial_out, hour_span, minute_span,
                               &hour_tangent, &pivot_tangent, &minute_tangent);

  s_point_count = sample_stem(connector_last, minute_connector_point, minute_point,
                              minute_release_length(), false) +
                  1;
  sample_hermite_piece(connector_first, pivot_index, hour_connector_point, pivot_point,
                       hour_tangent, pivot_tangent, hour_span);
  sample_hermite_piece(pivot_index, connector_last, pivot_point, minute_connector_point,
                       pivot_tangent, minute_tangent, minute_span);
  return pivot_index;
}

/* --- Width ---------------------------------------------------------------- */

/*
 * After the swell at the hour tip, the width falls from the stroke weight to
 * the minute tip as the square of the arc still to go:
 *
 *   w = tip + (body - tip) (1 - u)^2,   u = 0 where the swell ends, 1 where
 *                                       the release starts
 *
 * There is no width set at the pivot and no special case near hand overlap:
 * the pivot sits at a near-fixed fraction of the arc for given hand
 * proportions, so the width it receives follows from the geometry, about
 * 3 px at the defaults.
 */
static float calculate_stroke_width(float arc_length, float total_length) {
  const float swell_end = hour_swell_length();
  if (arc_length <= swell_end) {
    return interpolate_float(HOUR_TIP_RATIO * stroke_weight(), stroke_weight(),
                             smooth_unit(arc_length / swell_end));
  }

  const float release_start = total_length - minute_release_length();
  if (arc_length > release_start) {
    return interpolate_float(
        minute_tip_width(), OUTLINE_WIDTH_COMPENSATION,
        smooth_unit((arc_length - release_start) / (total_length - release_start)));
  }

  const float remaining =
      1.0f - clamp_float((arc_length - swell_end) / (release_start - swell_end), 0.0f, 1.0f);
  return minute_tip_width() + (stroke_weight() - minute_tip_width()) * remaining * remaining;
}

/* --- Stroke polygon ------------------------------------------------------- */

/* The bisector of the two adjacent chords; the single chord at either end. */
static Vec2 calculate_centerline_tangent(int index) {
  const int last_index = s_point_count - 1;
  if (index <= 0) {
    return direction_between(s_centerline[0], s_centerline[1]);
  }
  if (index >= last_index) {
    return direction_between(s_centerline[last_index - 1], s_centerline[last_index]);
  }

  const Vec2 incoming_delta = subtract_vec2(s_centerline[index], s_centerline[index - 1]);
  const Vec2 outgoing_delta = subtract_vec2(s_centerline[index + 1], s_centerline[index]);
  const Vec2 incoming_direction = multiply_vec2(incoming_delta, 1.0f / length_vec2(incoming_delta));
  const Vec2 outgoing_direction = multiply_vec2(outgoing_delta, 1.0f / length_vec2(outgoing_delta));
  const Vec2 direction_sum = add_vec2(incoming_direction, outgoing_direction);
  const float direction_sum_length = length_vec2(direction_sum);

  /* The fold at exact overlap reverses the centerline: no bisector. */
  if (direction_sum_length < VECTOR_EPSILON) {
    return outgoing_direction;
  }
  return multiply_vec2(direction_sum, 1.0f / direction_sum_length);
}

static void build_stroke_polygon(void) {
  s_cumulative_length[0] = 0.0f;
  for (int index = 1; index < s_point_count; ++index) {
    s_cumulative_length[index] =
        s_cumulative_length[index - 1] +
        distance_between(s_centerline[index - 1], s_centerline[index]);
  }
  const float total_length = s_cumulative_length[s_point_count - 1];

  /* The width at the minute tip is always zero, so the outline closes there
     to a single point. */
  for (int index = 0; index < s_point_count; ++index) {
    const float stroke_width = calculate_stroke_width(s_cumulative_length[index], total_length);
    const float adjusted_width = stroke_width - OUTLINE_WIDTH_COMPENSATION;
    const float polygon_width = adjusted_width > 0.0f ? adjusted_width : 0.0f;
    const float half_width = polygon_width * 0.5f;
    const Vec2 tangent = calculate_centerline_tangent(index);
    const Vec2 offset = multiply_vec2(make_vec2(-tangent.y, tangent.x), half_width);
    s_polygon_points[index] =
        vec2_to_gpoint_toward(add_vec2(s_centerline[index], offset), s_centerline[index]);
    s_polygon_points[2 * s_point_count - 1 - index] =
        vec2_to_gpoint_toward(subtract_vec2(s_centerline[index], offset), s_centerline[index]);
  }
  s_stroke_path.num_points = (uint32_t)(2 * s_point_count);
}

/* Builds the stroke for `minutes` past twelve (0-719) on a face filling
   `bounds`; returns the index of the pivot sample. */
static int build_stroke(GRect bounds, int minutes) {
  const Vec2 center = make_vec2(bounds.origin.x + bounds.size.w * 0.5f,
                                bounds.origin.y + bounds.size.h * 0.5f);
  const float radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) * 0.5f;
  const int pivot_index =
      build_centerline(center, radius, TRIG_MAX_ANGLE * minutes / (12 * 60),
                       TRIG_MAX_ANGLE * (minutes % 60) / 60);
  build_stroke_polygon();
  return pivot_index;
}

/* --- Watch side: drawing, settings, time and lifecycle -------------------- */

static Window *s_main_window;
static Layer *s_canvas_layer;
static int s_minutes; /* past twelve, 0-719 */

/* The geometry is rebuilt on every draw: a draw comes once a minute, and a
   rebuild is about a hundred square roots. */
static void canvas_update_proc(Layer *layer, GContext *ctx) {
  const int pivot_index = build_stroke(layer_get_bounds(layer), s_minutes);

  /* The context starts antialiased, 1 px; the edges blend into what is
     under them, so the background goes down first. */
  const GColor stroke_color = (GColor){.argb = s_settings.stroke_argb};
  graphics_context_set_fill_color(ctx, (GColor){.argb = s_settings.background_argb});
  graphics_fill_rect(ctx, layer_get_bounds(layer), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, stroke_color);
  gpath_draw_filled(ctx, &s_stroke_path);
  graphics_context_set_stroke_color(ctx, stroke_color);
  gpath_draw_outline(ctx, &s_stroke_path);

  /* A hard 1 px core along the minute half, where the fill gives out. */
  graphics_context_set_antialiased(ctx, false);
  GPoint previous = vec2_to_gpoint(s_centerline[pivot_index]);
  for (int index = pivot_index + 1; index < s_point_count; ++index) {
    const GPoint current = vec2_to_gpoint(s_centerline[index]);
    if (!gpoint_equal(&current, &previous)) {
      graphics_draw_line(ctx, previous, current);
    }
    previous = current;
  }
}

static void redraw(void) {
  if (s_canvas_layer) {
    layer_mark_dirty(s_canvas_layer);
  }
}

/* --- Settings ------------------------------------------------------------- */

#define SETTINGS_PERSIST_KEY 1

static uint8_t clamp_setting(int32_t value, int32_t minimum, int32_t maximum) {
  return (uint8_t)(value < minimum ? minimum : (value > maximum ? maximum : value));
}

/* Out-of-range values, from an old phone page or an old stored record, are
   pulled into range rather than rejected. */
static Settings clamped_settings(Settings settings) {
  settings.version = SETTINGS_VERSION;
  settings.stroke_weight =
      clamp_setting(settings.stroke_weight, STROKE_WEIGHT_MIN, STROKE_WEIGHT_MAX);
  settings.minute_tip_tenths =
      clamp_setting(settings.minute_tip_tenths, MINUTE_TIP_TENTHS_MIN, MINUTE_TIP_TENTHS_MAX);
  settings.minute_length_percent = clamp_setting(
      settings.minute_length_percent, MINUTE_LENGTH_PERCENT_MIN, MINUTE_LENGTH_PERCENT_MAX);
  settings.hour_length_percent = clamp_setting(settings.hour_length_percent,
                                               HOUR_LENGTH_PERCENT_MIN, HOUR_LENGTH_PERCENT_MAX);
  settings.background_argb |= GColorBlackARGB8; /* opaque: the alpha bits set */
  settings.stroke_argb |= GColorBlackARGB8;
  return settings;
}

static void load_settings(void) {
  Settings stored;
  if (persist_read_data(SETTINGS_PERSIST_KEY, &stored, sizeof(stored)) == (int)sizeof(stored) &&
      stored.version == SETTINGS_VERSION) {
    s_settings = clamped_settings(stored);
  }
}

/* The page sends every setting as a 32-bit integer; anything else is
   ignored. */
static void read_setting(DictionaryIterator *iterator, uint32_t key, uint8_t *setting) {
  const Tuple *tuple = dict_find(iterator, key);
  if (tuple && (tuple->type == TUPLE_INT || tuple->type == TUPLE_UINT) && tuple->length == 4) {
    *setting = clamp_setting(tuple->value->int32, 0, 255);
  }
}

/* Colors arrive as 0xRRGGBB, one of the 64 the page offers. */
static void read_color(DictionaryIterator *iterator, uint32_t key, uint8_t *argb) {
  const Tuple *tuple = dict_find(iterator, key);
  if (tuple && (tuple->type == TUPLE_INT || tuple->type == TUPLE_UINT) && tuple->length == 4) {
    *argb = GColorFromHEX(tuple->value->uint32).argb;
  }
}

static void inbox_received_handler(DictionaryIterator *iterator, void *context) {
  Settings incoming = s_settings;
  read_setting(iterator, MESSAGE_KEY_StrokeWeight, &incoming.stroke_weight);
  read_setting(iterator, MESSAGE_KEY_MinuteTip, &incoming.minute_tip_tenths);
  read_setting(iterator, MESSAGE_KEY_MinuteLength, &incoming.minute_length_percent);
  read_setting(iterator, MESSAGE_KEY_HourLength, &incoming.hour_length_percent);
  read_color(iterator, MESSAGE_KEY_BackgroundColor, &incoming.background_argb);
  read_color(iterator, MESSAGE_KEY_StrokeColor, &incoming.stroke_argb);
  s_settings = clamped_settings(incoming);
  persist_write_data(SETTINGS_PERSIST_KEY, &s_settings, sizeof(s_settings));
  redraw();
}

/* --- Time ----------------------------------------------------------------- */

#ifdef CALLIGRAPHY_DEBUG_TIME
static int s_debug_offset_minutes;
#endif

static void set_time(const struct tm *local_time) {
  int minutes = (local_time->tm_hour % 12) * 60 + local_time->tm_min;
#ifdef CALLIGRAPHY_DEBUG_TIME
  minutes = (minutes + s_debug_offset_minutes) % (12 * 60);
#endif
  s_minutes = minutes;
  redraw();
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) { set_time(tick_time); }

#ifdef CALLIGRAPHY_DEBUG_TIME
static void step_debug_time(int minutes) {
  s_debug_offset_minutes = (s_debug_offset_minutes + minutes) % (12 * 60);
  const time_t now = time(NULL);
  set_time(localtime(&now));
}

static void minute_click_handler(ClickRecognizerRef recognizer, void *context) {
  step_debug_time(1);
}

static void hour_click_handler(ClickRecognizerRef recognizer, void *context) {
  step_debug_time(60);
}

static void click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, minute_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, hour_click_handler);
}
#endif

/* --- Lifecycle ------------------------------------------------------------ */

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  s_canvas_layer = layer_create(layer_get_bounds(window_layer));
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(window_layer, s_canvas_layer);
}

static void main_window_unload(Window *window) {
  layer_destroy(s_canvas_layer);
  s_canvas_layer = NULL;
}

static void init(void) {
  load_settings();
  app_message_register_inbox_received(inbox_received_handler);
  app_message_open(128, 64);

  const time_t now = time(NULL);
  set_time(localtime(&now));

  s_main_window = window_create();
  window_set_background_color(s_main_window, GColorBlack);
#ifdef CALLIGRAPHY_DEBUG_TIME
  window_set_click_config_provider(s_main_window, click_config_provider);
#endif
  window_set_window_handlers(s_main_window, (WindowHandlers){
                                                .load = main_window_load,
                                                .unload = main_window_unload,
                                            });
  window_stack_push(s_main_window, false);
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  app_message_deregister_callbacks();
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
