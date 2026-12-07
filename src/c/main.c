#include <pebble.h>

/*
 * Calligraph: A minimalist calligraphic analog watchface for Pebble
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
 */

/* Development controls when compiled as a watchapp:
 *   UP   = advance one minute
 *   DOWN = advance one hour
 */
#define ENABLE_DEBUG_TIME 0

#define DRAW_ANTIALIASED_OUTLINE 1
#define DRAW_MINUTE_PIXEL_CORE 1

/*
 * Sampling.  Each piece of the stroke gets the fewest segments that keep the
 * drawn edge within EDGE_TOLERANCE of the true edge, with samples no closer
 * than MINIMUM_SAMPLE_SPACING (closer vertices round onto the same pixels and
 * the outline draws stray spurs):
 *
 *   hour swell     ceil(swell length / MINIMUM_SAMPLE_SPACING)
 *   minute release ceil(release length / MINIMUM_SAMPLE_SPACING), none when
 *                  the minute tip has no fill (a 1 px tip)
 *   rest of a stem 1 (the width varies too slowly to need more)
 *   connector      ceil(sqrt(CONNECTOR_ERROR_COEFFICIENT * radius /
 *                            EDGE_TOLERANCE)), 21 on emery, 24 on gabbro
 *
 * The counts depend only on the face radius and the body width, so they are
 * fixed for a given display; the arrays are sized for the largest.
 */
#define EDGE_TOLERANCE 0.25f
#define MINIMUM_SAMPLE_SPACING 1.0f
#define CONNECTOR_ERROR_COEFFICIENT 1.04f

#define HOUR_SWELL_SEGMENTS_MAX 8
#define MINUTE_RELEASE_SEGMENTS_MAX 8
#define CONNECTOR_SEGMENTS_MIN 4
#define CONNECTOR_SEGMENTS_MAX 32

/* Hour tip, swell samples, the rest of the hour stem, the connector, the rest
   of the minute stem, and the release samples. */
#define CENTERLINE_POINT_CAPACITY \
  (1 + HOUR_SWELL_SEGMENTS_MAX + 1 + \
   CONNECTOR_SEGMENTS_MAX + 1 + MINUTE_RELEASE_SEGMENTS_MAX)

#define POLYGON_POINT_CAPACITY \
  (CENTERLINE_POINT_CAPACITY * 2)

#if CENTERLINE_POINT_CAPACITY > 255
#error CENTERLINE_POINT_CAPACITY must fit in uint8_t
#endif

/*
 * Settings, changed from the phone (src/pkjs).  Widths are whole pixels with
 * their own range and default per watch; the minute tip is kept in half
 * pixels; hand lengths are percent: the minute hand of the face radius, the
 * hour hand of the minute hand.
 */
#define SETTINGS_VERSION 1

#define STROKE_WEIGHT_DEFAULT_EMERY 6
#define STROKE_WEIGHT_MIN_EMERY 5
#define STROKE_WEIGHT_MAX_EMERY 15
#define MINUTE_TIP_HALF_PX_MAX_EMERY 10

#define STROKE_WEIGHT_DEFAULT_GABBRO 8
#define STROKE_WEIGHT_MIN_GABBRO 6
#define STROKE_WEIGHT_MAX_GABBRO 20
#define MINUTE_TIP_HALF_PX_MAX_GABBRO 12

#if defined(PBL_PLATFORM_GABBRO)
#define STROKE_WEIGHT_DEFAULT STROKE_WEIGHT_DEFAULT_GABBRO
#define STROKE_WEIGHT_MIN STROKE_WEIGHT_MIN_GABBRO
#define STROKE_WEIGHT_MAX STROKE_WEIGHT_MAX_GABBRO
#define MINUTE_TIP_HALF_PX_MAX MINUTE_TIP_HALF_PX_MAX_GABBRO
#else
#define STROKE_WEIGHT_DEFAULT STROKE_WEIGHT_DEFAULT_EMERY
#define STROKE_WEIGHT_MIN STROKE_WEIGHT_MIN_EMERY
#define STROKE_WEIGHT_MAX STROKE_WEIGHT_MAX_EMERY
#define MINUTE_TIP_HALF_PX_MAX MINUTE_TIP_HALF_PX_MAX_EMERY
#endif

#define MINUTE_TIP_HALF_PX_DEFAULT 2
#define MINUTE_TIP_HALF_PX_MIN 2

#define MINUTE_LENGTH_PERCENT_DEFAULT 90
#define MINUTE_LENGTH_PERCENT_MIN 80
#define MINUTE_LENGTH_PERCENT_MAX 95

#define HOUR_LENGTH_PERCENT_DEFAULT 67
#define HOUR_LENGTH_PERCENT_MIN 60
#define HOUR_LENGTH_PERCENT_MAX 80

#define HOUR_STEM_RATIO 0.25f
#define MINUTE_STEM_RATIO 0.4f

/* The hour tip and the swell up to the body scale with the body width, so the
   tip is the same shape at every width. */
#define HOUR_TIP_RATIO 0.5f
#define HOUR_SWELL_RATIO (1.0f / 3.0f)

/* The minute end mirrors the hour end: the taper reaches the minute tip, then
   over MINUTE_RELEASE_RATIO * that width of arc the stroke closes to a point.
   With a 1 px minute tip there is no fill left to close, and no release. */
#define MINUTE_RELEASE_RATIO (1.0f / 3.0f)

#if DRAW_ANTIALIASED_OUTLINE
#define OUTLINE_WIDTH_COMPENSATION 1.0f
#else
#define OUTLINE_WIDTH_COMPENSATION 0.0f
#endif

#define VECTOR_EPSILON 0.0001f
#define ROUNDING_TIE_TOLERANCE 0.0001f
#define SOLVER_EPSILON 0.00001f
#define MIN_PARAMETER_LENGTH 0.001f
#define SOLVER_REGULARIZATION 0.0001f
#define MAX_SOLVER_RESULT_MAGNITUDE 100.0f

#define SOLVER_VARIABLE_COUNT 4
#define SOLVER_AUGMENTED_COLUMN_COUNT 5

typedef struct {
  float x;
  float y;
} Vec2;

typedef struct {
  int32_t hour;
  int32_t minute;
} ClockAngles;

typedef struct {
  uint8_t pivot_index;
} CenterlineResult;

typedef struct {
  uint8_t version;
  uint8_t stroke_weight;
  uint8_t minute_tip_half_px;
  uint8_t minute_length_percent;
  uint8_t hour_length_percent;
} Settings;

typedef struct {
  GRect bounds;
  uint16_t time_key;
  uint8_t pivot_index;
  bool valid;
} GeometryState;

typedef struct {
  /*
   * Columns 0 through 3 contain the coefficient matrix.
   * Column 4 contains the right-hand side and, after solving,
   * the solution.
   */
  float augmented
    [SOLVER_VARIABLE_COUNT]
    [SOLVER_AUGMENTED_COLUMN_COUNT];

  /*
   * These coefficient arrays have a fixed sparse structure.
   * Their constant entries are initialized once during init().
   * Only the two radial entries change for each geometry rebuild.
   */
  Vec2 hour_start_coefficients
    [SOLVER_VARIABLE_COUNT];

  Vec2 hour_end_coefficients
    [SOLVER_VARIABLE_COUNT];

  Vec2 minute_start_coefficients
    [SOLVER_VARIABLE_COUNT];

  Vec2 minute_end_coefficients
    [SOLVER_VARIABLE_COUNT];
} SolverWorkspace;

static Window *s_main_window;
static Layer *s_canvas_layer;
static GPath *s_stroke_path;

static bool s_tick_timer_subscribed;
static struct tm s_current_time;

#if ENABLE_DEBUG_TIME
static int32_t s_debug_offset_minutes;
#endif

static Vec2 s_centerline[CENTERLINE_POINT_CAPACITY];
static float s_cumulative_length[CENTERLINE_POINT_CAPACITY];
static GPoint s_polygon_points[POLYGON_POINT_CAPACITY];
static uint8_t s_centerline_point_count;

static GeometryState s_geometry_state;

static Settings s_settings = {
  .version = SETTINGS_VERSION,
  .stroke_weight = STROKE_WEIGHT_DEFAULT,
  .minute_tip_half_px = MINUTE_TIP_HALF_PX_DEFAULT,
  .minute_length_percent = MINUTE_LENGTH_PERCENT_DEFAULT,
  .hour_length_percent = HOUR_LENGTH_PERCENT_DEFAULT
};
static SolverWorkspace s_solver_workspace;

static GPathInfo s_path_info = {
  .num_points = 0,
  .points = s_polygon_points
};

static const Vec2 UNIT_X_VECTOR = {
  .x = 1.0f,
  .y = 0.0f
};

static const Vec2 UNIT_Y_VECTOR = {
  .x = 0.0f,
  .y = 1.0f
};

/* ------------------------------------------------------------------------- */
/* Math                                                                      */
/* ------------------------------------------------------------------------- */

static float clamp_float(
    float value,
    float minimum,
    float maximum
) {
  if (value < minimum) {
    return minimum;
  }

  if (value > maximum) {
    return maximum;
  }

  return value;
}

static float absolute_float(float value) {
  return value < 0.0f
    ? -value
    : value;
}

/*
 * IEEE-754 exponent estimate followed by three Newton refinements.
 * This is retained to avoid depending on firmware-specific floating-point
 * square-root availability.
 */
static float square_root_float(float value) {
  if (value <= 0.0f) {
    return 0.0f;
  }

  union {
    float value;
    uint32_t bits;
  } estimate = {
    .value = value
  };

  estimate.bits =
    (estimate.bits >> 1) +
    0x1FC00000u;

  for (int iteration = 0; iteration < 3; ++iteration) {
    estimate.value =
      0.5f *
      (
        estimate.value +
        value / estimate.value
      );
  }

  return estimate.value;
}

static float interpolate_float(
    float a,
    float b,
    float amount
) {
  return a + (b - a) * amount;
}

static float smooth_unit(float value) {
  const float position =
    clamp_float(value, 0.0f, 1.0f);

  return
    position *
    position *
    (3.0f - 2.0f * position);
}

static float safe_parameter_length(float length) {
  return length > MIN_PARAMETER_LENGTH
    ? length
    : MIN_PARAMETER_LENGTH;
}

static Vec2 make_vec2(float x, float y) {
  return (Vec2) {
    .x = x,
    .y = y
  };
}

static Vec2 add_vec2(Vec2 a, Vec2 b) {
  return make_vec2(
    a.x + b.x,
    a.y + b.y
  );
}

static Vec2 subtract_vec2(Vec2 a, Vec2 b) {
  return make_vec2(
    a.x - b.x,
    a.y - b.y
  );
}

static Vec2 multiply_vec2(Vec2 vector, float amount) {
  return make_vec2(
    vector.x * amount,
    vector.y * amount
  );
}

static float dot_vec2(Vec2 a, Vec2 b) {
  return
    a.x * b.x +
    a.y * b.y;
}

static float length_vec2(Vec2 vector) {
  return square_root_float(
    vector.x * vector.x +
    vector.y * vector.y
  );
}

static float distance_between(Vec2 a, Vec2 b) {
  return length_vec2(
    subtract_vec2(b, a)
  );
}

static Vec2 normalize_vec2(Vec2 vector) {
  const float length =
    length_vec2(vector);

  if (length < VECTOR_EPSILON) {
    return make_vec2(0.0f, -1.0f);
  }

  return multiply_vec2(
    vector,
    1.0f / length
  );
}

static Vec2 direction_between(Vec2 from, Vec2 to) {
  return normalize_vec2(
    subtract_vec2(to, from)
  );
}

static int16_t round_coordinate(float value) {
  return value >= 0.0f
    ? (int16_t)(value + 0.5f)
    : (int16_t)(value - 0.5f);
}

static GPoint vec2_to_gpoint(Vec2 point) {
  return GPoint(
    round_coordinate(point.x),
    round_coordinate(point.y)
  );
}

/*
 * Rounds like round_coordinate, except that a value halfway between two pixels
 * goes to the one nearer `reference`.  Used for the stroke outline with the
 * centerline as the reference: when a hand lies along an axis its centerline
 * sits on whole pixels, an even width puts both edges exactly on .5, and
 * rounding half away from zero would move both edges the same way, leaving
 * the stroke one pixel heavier on one side.
 */
static int16_t round_coordinate_toward(
    float value,
    float reference
) {
  const int16_t nearest =
    round_coordinate(value);

  const float offset =
    value - (float)nearest;

  if (
    absolute_float(
      absolute_float(offset) - 0.5f
    ) >= ROUNDING_TIE_TOLERANCE
  ) {
    return nearest;
  }

  const int16_t other =
    offset > 0.0f
      ? (int16_t)(nearest + 1)
      : (int16_t)(nearest - 1);

  return absolute_float((float)other - reference) <
         absolute_float((float)nearest - reference)
    ? other
    : nearest;
}

static GPoint vec2_to_gpoint_toward(
    Vec2 point,
    Vec2 reference
) {
  return GPoint(
    round_coordinate_toward(point.x, reference.x),
    round_coordinate_toward(point.y, reference.y)
  );
}

/* The smallest integer not below a non-negative value. */
static int ceiling_count(float value) {
  int count =
    (int)value;

  if ((float)count < value) {
    ++count;
  }

  return count;
}

static int clamp_int(int value, int minimum, int maximum) {
  return value < minimum
    ? minimum
    : (value > maximum ? maximum : value);
}

static float stroke_weight(void) {
  return (float)s_settings.stroke_weight;
}

static float minute_tip_width(void) {
  return 0.5f * (float)s_settings.minute_tip_half_px;
}

static float minute_length_ratio(void) {
  return 0.01f * (float)s_settings.minute_length_percent;
}

static float hour_length_ratio(void) {
  return minute_length_ratio() *
    0.01f * (float)s_settings.hour_length_percent;
}

static float hour_swell_length(void) {
  return HOUR_SWELL_RATIO * stroke_weight();
}

static float minute_release_length(void) {
  return minute_tip_width() >
         OUTLINE_WIDTH_COMPENSATION + VECTOR_EPSILON
    ? MINUTE_RELEASE_RATIO * minute_tip_width()
    : 0.0f;
}

static int connector_segment_count(float maximum_radius) {
  return clamp_int(
    ceiling_count(
      square_root_float(
        CONNECTOR_ERROR_COEFFICIENT *
        maximum_radius /
        EDGE_TOLERANCE
      )
    ),
    CONNECTOR_SEGMENTS_MIN,
    CONNECTOR_SEGMENTS_MAX
  );
}

/* ------------------------------------------------------------------------- */
/* Clock geometry                                                            */
/* ------------------------------------------------------------------------- */

static Vec2 point_on_clock(
    Vec2 center,
    int32_t pebble_angle,
    float length
) {
  const float coordinate_scale =
    length / (float)TRIG_MAX_RATIO;

  return make_vec2(
    center.x +
      (float)sin_lookup(pebble_angle) *
      coordinate_scale,

    center.y -
      (float)cos_lookup(pebble_angle) *
      coordinate_scale
  );
}

static int32_t minute_to_pebble_angle(int minutes) {
  return (int32_t)(
    ((int64_t)TRIG_MAX_ANGLE * minutes) /
    60
  );
}

static int32_t hour_to_pebble_angle(
    int hours,
    int minutes
) {
  const int total_minutes =
    (hours % 12) * 60 + minutes;

  return (int32_t)(
    ((int64_t)TRIG_MAX_ANGLE * total_minutes) /
    (12 * 60)
  );
}

static ClockAngles get_current_clock_angles(void) {
  const int hours =
    s_current_time.tm_hour % 12;

  const int minutes =
    s_current_time.tm_min;

  return (ClockAngles) {
    .hour = hour_to_pebble_angle(
      hours,
      minutes
    ),

    .minute = minute_to_pebble_angle(
      minutes
    )
  };
}

static uint16_t get_current_time_key(void) {
  return (uint16_t)(
    (s_current_time.tm_hour % 12) * 60 +
    s_current_time.tm_min
  );
}

/* ------------------------------------------------------------------------- */
/* Pivot                                                                     */
/* ------------------------------------------------------------------------- */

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
 * Written as cos/(1 + sin) rather than the algebraically identical
 * (1 - sin)/cos so that there is no 0/0 at opposition, and so that the whole
 * rule needs nothing but square roots -- no atan, no division by a vanishing
 * cosine.
 *
 * Two properties this has and its predecessor did not.  It carries no tuned
 * constants: every term is either a half-angle of the hand separation or a
 * stem radius.  And it scales with the stems rather than with the face, so
 * changing a stem ratio moves the pivot with the curve instead of leaving it
 * behind; the previous rule was anchored to the face radius, so the pivot sat
 * 12.6 px from the centre at quadrature no matter what the stems were doing.
 */
static Vec2 calculate_pivot_point(
    Vec2 center,
    Vec2 hour_connector_point,
    Vec2 minute_connector_point
) {
  const Vec2 hour_radial =
    direction_between(
      center,
      hour_connector_point
    );

  const Vec2 minute_radial =
    direction_between(
      center,
      minute_connector_point
    );

  const Vec2 direction_sum =
    add_vec2(
      hour_radial,
      minute_radial
    );

  const float direction_sum_length =
    length_vec2(direction_sum);

  /*
   * Hands exactly opposed: there is no bisector, and no offset is wanted.
   */
  if (direction_sum_length < VECTOR_EPSILON) {
    return center;
  }

  const float radial_dot =
    clamp_float(
      dot_vec2(
        hour_radial,
        minute_radial
      ),
      -1.0f,
      1.0f
    );

  const float cosine_half_angle =
    square_root_float(
      clamp_float(
        0.5f *
        (1.0f + radial_dot),
        0.0f,
        1.0f
      )
    );

  const float sine_half_angle =
    square_root_float(
      clamp_float(
        0.5f *
        (1.0f - radial_dot),
        0.0f,
        1.0f
      )
    );

  const float hour_inner_radius =
    distance_between(
      center,
      hour_connector_point
    );

  const float minute_inner_radius =
    distance_between(
      center,
      minute_connector_point
    );

  const float smaller_inner_radius =
    hour_inner_radius < minute_inner_radius
      ? hour_inner_radius
      : minute_inner_radius;

  const float pivot_offset =
    smaller_inner_radius *
    cosine_half_angle *
    sine_half_angle /
    (1.0f + sine_half_angle);

  return add_vec2(
    center,
    multiply_vec2(
      direction_sum,
      pivot_offset / direction_sum_length
    )
  );
}

/* ------------------------------------------------------------------------- */
/* Four-by-four linear solver                                                */
/* ------------------------------------------------------------------------- */

static void clear_augmented_system(
    float augmented
      [SOLVER_VARIABLE_COUNT]
      [SOLVER_AUGMENTED_COLUMN_COUNT]
) {
  for (
      int row = 0;
      row < SOLVER_VARIABLE_COUNT;
      ++row
  ) {
    for (
        int column = 0;
        column < SOLVER_AUGMENTED_COLUMN_COUNT;
        ++column
    ) {
      augmented[row][column] = 0.0f;
    }
  }
}

static bool solve_augmented_system_4x4(
    float augmented
      [SOLVER_VARIABLE_COUNT]
      [SOLVER_AUGMENTED_COLUMN_COUNT]
) {
  for (
      int pivot_column = 0;
      pivot_column < SOLVER_VARIABLE_COUNT;
      ++pivot_column
  ) {
    int pivot_row =
      pivot_column;

    float largest_value =
      absolute_float(
        augmented[pivot_row][pivot_column]
      );

    for (
        int row = pivot_column + 1;
        row < SOLVER_VARIABLE_COUNT;
        ++row
    ) {
      const float candidate =
        absolute_float(
          augmented[row][pivot_column]
        );

      if (candidate > largest_value) {
        largest_value = candidate;
        pivot_row = row;
      }
    }

    if (largest_value < SOLVER_EPSILON) {
      return false;
    }

    if (pivot_row != pivot_column) {
      for (
          int column = pivot_column;
          column < SOLVER_AUGMENTED_COLUMN_COUNT;
          ++column
      ) {
        const float temporary =
          augmented[pivot_column][column];

        augmented[pivot_column][column] =
          augmented[pivot_row][column];

        augmented[pivot_row][column] =
          temporary;
      }
    }

    const float pivot_value =
      augmented[pivot_column][pivot_column];

    /*
     * Retain per-element division rather than reciprocal
     * multiplication to preserve floating-point behavior.
     */
    for (
        int column = pivot_column;
        column < SOLVER_AUGMENTED_COLUMN_COUNT;
        ++column
    ) {
      augmented[pivot_column][column] /=
        pivot_value;
    }

    for (
        int row = 0;
        row < SOLVER_VARIABLE_COUNT;
        ++row
    ) {
      if (row == pivot_column) {
        continue;
      }

      const float factor =
        augmented[row][pivot_column];

      if (absolute_float(factor) < SOLVER_EPSILON) {
        continue;
      }

      for (
          int column = pivot_column;
          column < SOLVER_AUGMENTED_COLUMN_COUNT;
          ++column
      ) {
        augmented[row][column] -=
          factor *
          augmented[pivot_column][column];
      }
    }
  }

  return true;
}

static bool solver_result_is_valid(
    float augmented
      [SOLVER_VARIABLE_COUNT]
      [SOLVER_AUGMENTED_COLUMN_COUNT]
) {
  for (
      int index = 0;
      index < SOLVER_VARIABLE_COUNT;
      ++index
  ) {
    const float value =
      augmented[index][SOLVER_VARIABLE_COUNT];

    if (
      value != value ||
      absolute_float(value) >
        MAX_SOLVER_RESULT_MAGNITUDE
    ) {
      return false;
    }
  }

  return true;
}

/* ------------------------------------------------------------------------- */
/* Minimum-bending spline                                                    */
/* ------------------------------------------------------------------------- */

static void add_minimum_bending_segment(
    float augmented
      [SOLVER_VARIABLE_COUNT]
      [SOLVER_AUGMENTED_COLUMN_COUNT],
    Vec2 start_point,
    Vec2 end_point,
    float safe_length,
    const Vec2 start_coefficients
      [SOLVER_VARIABLE_COUNT],
    const Vec2 end_coefficients
      [SOLVER_VARIABLE_COUNT]
) {
  const float inverse_length =
    1.0f / safe_length;

  const float inverse_length_squared =
    inverse_length * inverse_length;

  const Vec2 chord =
    subtract_vec2(
      end_point,
      start_point
    );

  for (
      int row = 0;
      row < SOLVER_VARIABLE_COUNT;
      ++row
  ) {
    augmented[row][SOLVER_VARIABLE_COUNT] +=
      12.0f *
      inverse_length_squared *
      dot_vec2(
        chord,
        add_vec2(
          start_coefficients[row],
          end_coefficients[row]
        )
      );

    for (
        int column = 0;
        column < SOLVER_VARIABLE_COUNT;
        ++column
    ) {
      const float same_endpoint_term =
        dot_vec2(
          start_coefficients[row],
          start_coefficients[column]
        ) +
        dot_vec2(
          end_coefficients[row],
          end_coefficients[column]
        );

      const float cross_endpoint_term =
        dot_vec2(
          start_coefficients[row],
          end_coefficients[column]
        ) +
        dot_vec2(
          start_coefficients[column],
          end_coefficients[row]
        );

      augmented[row][column] +=
        inverse_length *
        (
          8.0f * same_endpoint_term +
          4.0f * cross_endpoint_term
        );
    }
  }
}

static void calculate_minimum_bending_derivatives(
    Vec2 hour_connector_point,
    Vec2 guide_point,
    Vec2 minute_connector_point,
    Vec2 hour_radial_in,
    Vec2 minute_radial_out,
    float safe_hour_span,
    float safe_minute_span,
    Vec2 *result_hour_derivative,
    Vec2 *result_guide_derivative,
    Vec2 *result_minute_derivative
) {
  float (*augmented)[SOLVER_AUGMENTED_COLUMN_COUNT] =
    s_solver_workspace.augmented;

  Vec2 *hour_start_coefficients =
    s_solver_workspace.hour_start_coefficients;

  Vec2 *hour_end_coefficients =
    s_solver_workspace.hour_end_coefficients;

  Vec2 *minute_start_coefficients =
    s_solver_workspace.minute_start_coefficients;

  Vec2 *minute_end_coefficients =
    s_solver_workspace.minute_end_coefficients;

  clear_augmented_system(augmented);

  /*
   * The remaining coefficient entries are fixed and were initialized
   * once in initialize_solver_workspace().
   */
  hour_start_coefficients[0] =
    hour_radial_in;

  minute_end_coefficients[3] =
    minute_radial_out;

  add_minimum_bending_segment(
    augmented,
    hour_connector_point,
    guide_point,
    safe_hour_span,
    hour_start_coefficients,
    hour_end_coefficients
  );

  add_minimum_bending_segment(
    augmented,
    guide_point,
    minute_connector_point,
    safe_minute_span,
    minute_start_coefficients,
    minute_end_coefficients
  );

  for (
      int index = 0;
      index < SOLVER_VARIABLE_COUNT;
      ++index
  ) {
    augmented[index][index] +=
      SOLVER_REGULARIZATION;
  }

  if (
    solve_augmented_system_4x4(augmented) &&
    solver_result_is_valid(augmented)
  ) {
    const float hour_solution =
      augmented[0][SOLVER_VARIABLE_COUNT];

    const float minute_solution =
      augmented[3][SOLVER_VARIABLE_COUNT];

    const float hour_magnitude =
      hour_solution > 0.0f
        ? hour_solution
        : 0.0f;

    const float minute_magnitude =
      minute_solution > 0.0f
        ? minute_solution
        : 0.0f;

    *result_hour_derivative =
      multiply_vec2(
        hour_radial_in,
        hour_magnitude
      );

    *result_guide_derivative =
      make_vec2(
        augmented[1][SOLVER_VARIABLE_COUNT],
        augmented[2][SOLVER_VARIABLE_COUNT]
      );

    *result_minute_derivative =
      multiply_vec2(
        minute_radial_out,
        minute_magnitude
      );

    return;
  }

  *result_hour_derivative =
    multiply_vec2(
      hour_radial_in,
      0.5f
    );

  *result_guide_derivative =
    direction_between(
      hour_connector_point,
      minute_connector_point
    );

  *result_minute_derivative =
    multiply_vec2(
      minute_radial_out,
      0.5f
    );
}

static void initialize_solver_workspace(void) {
  /*
   * Static storage is already zero-filled. Set only the four fixed
   * nonzero coefficient entries.
   *
   * Hour connector:
   *   D0 = x[0] * hour_radial_in
   *   D1 = (x[1], x[2])
   *
   * Minute connector:
   *   D0 = (x[1], x[2])
   *   D1 = x[3] * minute_radial_out
   */
  s_solver_workspace
    .hour_end_coefficients[1] =
      UNIT_X_VECTOR;

  s_solver_workspace
    .hour_end_coefficients[2] =
      UNIT_Y_VECTOR;

  s_solver_workspace
    .minute_start_coefficients[1] =
      UNIT_X_VECTOR;

  s_solver_workspace
    .minute_start_coefficients[2] =
      UNIT_Y_VECTOR;
}

/* ------------------------------------------------------------------------- */
/* Sampling                                                                  */
/* ------------------------------------------------------------------------- */

static Vec2 cubic_hermite(
    Vec2 start_point,
    Vec2 end_point,
    Vec2 start_derivative,
    Vec2 end_derivative,
    float parameter_length,
    float amount
) {
  const float t =
    clamp_float(amount, 0.0f, 1.0f);

  const float t_squared =
    t * t;

  const float t_cubed =
    t_squared * t;

  const float h00 =
    2.0f * t_cubed -
    3.0f * t_squared +
    1.0f;

  const float h10 =
    t_cubed -
    2.0f * t_squared +
    t;

  const float h01 =
    -2.0f * t_cubed +
    3.0f * t_squared;

  const float h11 =
    t_cubed -
    t_squared;

  return make_vec2(
    h00 * start_point.x +
      h10 *
      parameter_length *
      start_derivative.x +
      h01 * end_point.x +
      h11 *
      parameter_length *
      end_derivative.x,

    h00 * start_point.y +
      h10 *
      parameter_length *
      start_derivative.y +
      h01 * end_point.y +
      h11 *
      parameter_length *
      end_derivative.y
  );
}

static void sample_hermite_section(
    int first_index,
    int last_index,
    Vec2 start_point,
    Vec2 end_point,
    Vec2 start_derivative,
    Vec2 end_derivative,
    float parameter_length
) {
  const int segment_count =
    last_index - first_index;

  if (segment_count <= 0) {
    s_centerline[first_index] =
      start_point;
    return;
  }

  const float inverse_segment_count =
    1.0f / (float)segment_count;

  for (
      int index = first_index;
      index <= last_index;
      ++index
  ) {
    const float amount =
      (float)(index - first_index) *
      inverse_segment_count;

    s_centerline[index] =
      cubic_hermite(
        start_point,
        end_point,
        start_derivative,
        end_derivative,
        parameter_length,
        amount
      );
  }
}

/*
 * The hour stem from its tip inward: samples about MINIMUM_SAMPLE_SPACING apart
 * across the swell, where the width changes fast, then one segment to the
 * connector point.  Returns the index of the connector point.
 */
static int fill_hour_stem_samples(
    Vec2 hour_point,
    Vec2 hour_connector_point
) {
  const float stem_length =
    distance_between(
      hour_point,
      hour_connector_point
    );

  if (stem_length < VECTOR_EPSILON) {
    s_centerline[0] =
      hour_point;
    s_centerline[1] =
      hour_connector_point;
    return 1;
  }

  float swell_length =
    hour_swell_length();

  if (swell_length > stem_length) {
    swell_length =
      stem_length;
  }

  const int swell_segments =
    clamp_int(
      ceiling_count(
        swell_length /
        MINIMUM_SAMPLE_SPACING
      ),
      1,
      HOUR_SWELL_SEGMENTS_MAX
    );

  const float step =
    swell_length /
    (float)swell_segments /
    stem_length;

  for (
      int index = 0;
      index <= swell_segments;
      ++index
  ) {
    const float amount =
      step * (float)index;

    s_centerline[index] =
      make_vec2(
        interpolate_float(
          hour_point.x,
          hour_connector_point.x,
          amount
        ),
        interpolate_float(
          hour_point.y,
          hour_connector_point.y,
          amount
        )
      );
  }

  if (stem_length - swell_length < VECTOR_EPSILON) {
    s_centerline[swell_segments] =
      hour_connector_point;
    return swell_segments;
  }

  s_centerline[swell_segments + 1] =
    hour_connector_point;

  return swell_segments + 1;
}

/*
 * The minute stem from its connector point at `first_index` out to the tip:
 * one segment to where the release starts, then samples about
 * MINIMUM_SAMPLE_SPACING apart across the release.  Without a release the stem
 * is one segment.  Returns the index of the tip.
 */
static int fill_minute_stem_samples(
    int first_index,
    Vec2 minute_connector_point,
    Vec2 minute_point
) {
  s_centerline[first_index] =
    minute_connector_point;

  const float stem_length =
    distance_between(
      minute_connector_point,
      minute_point
    );

  float release_length =
    minute_release_length();

  if (release_length > stem_length) {
    release_length =
      stem_length;
  }

  if (
    release_length < VECTOR_EPSILON ||
    stem_length < VECTOR_EPSILON
  ) {
    s_centerline[first_index + 1] =
      minute_point;
    return first_index + 1;
  }

  const int release_segments =
    clamp_int(
      ceiling_count(
        release_length /
        MINIMUM_SAMPLE_SPACING
      ),
      1,
      MINUTE_RELEASE_SEGMENTS_MAX
    );

  int index =
    first_index;

  /* The release start, then each release sample, nearest the tip last. */
  for (
      int step = release_segments;
      step >= 0;
      --step
  ) {
    const float amount =
      1.0f -
      release_length *
      (float)step /
      (float)release_segments /
      stem_length;

    if (amount <= VECTOR_EPSILON) {
      continue;
    }

    ++index;

    s_centerline[index] =
      make_vec2(
        interpolate_float(
          minute_connector_point.x,
          minute_point.x,
          amount
        ),
        interpolate_float(
          minute_connector_point.y,
          minute_point.y,
          amount
        )
      );
  }

  s_centerline[index] =
    minute_point;

  return index;
}

/* ------------------------------------------------------------------------- */
/* Centerline                                                                */
/* ------------------------------------------------------------------------- */

static CenterlineResult build_centerline(
    Vec2 center,
    float maximum_radius,
    int32_t hour_angle,
    int32_t minute_angle
) {
  CenterlineResult result = {
    .pivot_index = 0
  };

  const float hour_length =
    maximum_radius *
    hour_length_ratio();

  const float minute_length =
    maximum_radius *
    minute_length_ratio();

  const Vec2 hour_point =
    point_on_clock(
      center,
      hour_angle,
      hour_length
    );

  const Vec2 minute_point =
    point_on_clock(
      center,
      minute_angle,
      minute_length
    );

  const Vec2 hour_radial_out =
    direction_between(
      center,
      hour_point
    );

  const Vec2 minute_radial_out =
    direction_between(
      center,
      minute_point
    );

  const Vec2 hour_radial_in =
    multiply_vec2(
      hour_radial_out,
      -1.0f
    );

  const Vec2 hour_connector_point =
    add_vec2(
      hour_point,
      multiply_vec2(
        hour_radial_in,
        hour_length *
        HOUR_STEM_RATIO
      )
    );

  const Vec2 minute_connector_point =
    subtract_vec2(
      minute_point,
      multiply_vec2(
        minute_radial_out,
        minute_length *
        MINUTE_STEM_RATIO
      )
    );

  /*
   * The pivot is placed from where the stems end, not from where the hands
   * end, so the connector points have to be in hand before it is placed.
   */
  const Vec2 guide_point =
    calculate_pivot_point(
      center,
      hour_connector_point,
      minute_connector_point
    );

  const int connector_segments =
    connector_segment_count(maximum_radius);

  const int connector_first_index =
    fill_hour_stem_samples(
      hour_point,
      hour_connector_point
    );

  const int connector_last_index =
    connector_first_index +
    connector_segments;


  const float hour_span =
    distance_between(
      hour_connector_point,
      guide_point
    );

  const float minute_span =
    distance_between(
      guide_point,
      minute_connector_point
    );

  const float safe_hour_span =
    safe_parameter_length(hour_span);

  const float safe_minute_span =
    safe_parameter_length(minute_span);

  const float total_connector_span =
    hour_span + minute_span;

  float hour_fraction =
    0.5f;

  if (total_connector_span > VECTOR_EPSILON) {
    hour_fraction =
      hour_span /
      total_connector_span;
  }

  int guide_index =
    connector_first_index +
    (int)(
      connector_segments *
      hour_fraction +
      0.5f
    );

  const int minimum_guide_index =
    connector_first_index + 2;

  const int maximum_guide_index =
    connector_last_index - 2;

  if (guide_index < minimum_guide_index) {
    guide_index =
      minimum_guide_index;
  } else if (guide_index > maximum_guide_index) {
    guide_index =
      maximum_guide_index;
  }

  result.pivot_index =
    (uint8_t)guide_index;

  Vec2 hour_derivative;
  Vec2 guide_derivative;
  Vec2 minute_derivative;

  calculate_minimum_bending_derivatives(
    hour_connector_point,
    guide_point,
    minute_connector_point,
    hour_radial_in,
    minute_radial_out,
    safe_hour_span,
    safe_minute_span,
    &hour_derivative,
    &guide_derivative,
    &minute_derivative
  );

  s_centerline_point_count =
    (uint8_t)(
      fill_minute_stem_samples(
        connector_last_index,
        minute_connector_point,
        minute_point
      ) + 1
    );

  sample_hermite_section(
    connector_first_index,
    guide_index,
    hour_connector_point,
    guide_point,
    hour_derivative,
    guide_derivative,
    safe_hour_span
  );

  sample_hermite_section(
    guide_index,
    connector_last_index,
    guide_point,
    minute_connector_point,
    guide_derivative,
    minute_derivative,
    safe_minute_span
  );

  return result;
}

/* ------------------------------------------------------------------------- */
/* Arc-length cache                                                          */
/* ------------------------------------------------------------------------- */

static void update_cumulative_lengths(void) {
  s_cumulative_length[0] =
    0.0f;

  for (
      int index = 1;
      index < s_centerline_point_count;
      ++index
  ) {
    s_cumulative_length[index] =
      s_cumulative_length[index - 1] +
      distance_between(
        s_centerline[index - 1],
        s_centerline[index]
      );
  }
}

/* ------------------------------------------------------------------------- */
/* Width profile                                                             */
/* ------------------------------------------------------------------------- */

/*
 * The hour tip is HOUR_TIP_RATIO of the body (the stroke weight).  Over the
 * first HOUR_SWELL_RATIO * body of arc the width swells to the body, then
 * falls to the minute tip as the square of the arc still to go:
 *
 *   w = tip + (body - tip) (1 - u)^2,   u = 0 where the swell ends, 1 where
 *                                       the release starts
 *
 * Over the release, the last MINUTE_RELEASE_RATIO * tip of arc, the width
 * closes from the minute tip to a point (the width at which the fill
 * vanishes), the hour swell mirrored.  A 1 px minute tip has no release.
 *
 * There is no width set at the pivot and no special case near hand overlap.
 * The pivot sits at a near-fixed fraction of the arc for given hand
 * proportions, so the width it receives follows from the geometry: about 3 px
 * as shipped.  The design record on the tools branch (docs/stroke-design.md,
 * section 5) has the alternatives that were rendered and why this one was kept.
 */
static float calculate_stroke_width(
    float arc_length,
    float total_length
) {
  float swell_end =
    hour_swell_length();

  if (swell_end > total_length) {
    swell_end =
      total_length;
  }

  if (arc_length <= swell_end) {
    const float swell_position =
      swell_end > VECTOR_EPSILON
        ? arc_length /
          swell_end
        : 1.0f;

    return interpolate_float(
      HOUR_TIP_RATIO *
      stroke_weight(),
      stroke_weight(),
      smooth_unit(swell_position)
    );
  }

  float release_start =
    total_length -
    minute_release_length();

  if (release_start < swell_end) {
    release_start =
      swell_end;
  }

  if (
    arc_length > release_start &&
    total_length - release_start > VECTOR_EPSILON
  ) {
    return interpolate_float(
      minute_tip_width(),
      OUTLINE_WIDTH_COMPENSATION,
      smooth_unit(
        (arc_length - release_start) /
        (total_length - release_start)
      )
    );
  }

  const float taper_length =
    release_start -
    swell_end;

  const float remaining =
    taper_length > VECTOR_EPSILON
      ? 1.0f -
        clamp_float(
          (
            arc_length -
            swell_end
          ) /
          taper_length,
          0.0f,
          1.0f
        )
      : 0.0f;

  return minute_tip_width() +
    (
      stroke_weight() -
      minute_tip_width()
    ) *
    remaining *
    remaining;
}

/* ------------------------------------------------------------------------- */
/* Stroke polygon                                                            */
/* ------------------------------------------------------------------------- */

static Vec2 calculate_centerline_tangent(int index) {
  if (index <= 0) {
    return direction_between(
      s_centerline[0],
      s_centerline[1]
    );
  }

  const int last_index =
    s_centerline_point_count - 1;

  if (index >= last_index) {
    return direction_between(
      s_centerline[last_index - 1],
      s_centerline[last_index]
    );
  }

  const Vec2 incoming_delta =
    subtract_vec2(
      s_centerline[index],
      s_centerline[index - 1]
    );

  const Vec2 outgoing_delta =
    subtract_vec2(
      s_centerline[index + 1],
      s_centerline[index]
    );

  const float incoming_length =
    length_vec2(incoming_delta);

  const float outgoing_length =
    length_vec2(outgoing_delta);

  if (
    incoming_length < VECTOR_EPSILON &&
    outgoing_length < VECTOR_EPSILON
  ) {
    return make_vec2(0.0f, -1.0f);
  }

  if (incoming_length < VECTOR_EPSILON) {
    return multiply_vec2(
      outgoing_delta,
      1.0f / outgoing_length
    );
  }

  if (outgoing_length < VECTOR_EPSILON) {
    return multiply_vec2(
      incoming_delta,
      1.0f / incoming_length
    );
  }

  const Vec2 incoming_direction =
    multiply_vec2(
      incoming_delta,
      1.0f / incoming_length
    );

  const Vec2 outgoing_direction =
    multiply_vec2(
      outgoing_delta,
      1.0f / outgoing_length
    );

  const Vec2 direction_sum =
    add_vec2(
      incoming_direction,
      outgoing_direction
    );

  const float direction_sum_length =
    length_vec2(direction_sum);

  if (direction_sum_length < VECTOR_EPSILON) {
    return outgoing_direction;
  }

  return multiply_vec2(
    direction_sum,
    1.0f / direction_sum_length
  );
}

static void build_stroke_polygon(void) {
  update_cumulative_lengths();

  const int point_count =
    s_centerline_point_count;

  const int polygon_point_count =
    point_count * 2;

  const float total_length =
    s_cumulative_length[
      point_count - 1
    ];

  for (
      int index = 0;
      index < point_count;
      ++index
  ) {
    const float stroke_width =
      calculate_stroke_width(
        s_cumulative_length[index],
        total_length
      );

    const float adjusted_width =
      stroke_width -
      OUTLINE_WIDTH_COMPENSATION;

    const float polygon_width =
      adjusted_width > 0.0f
        ? adjusted_width
        : 0.0f;

    const float half_width =
      polygon_width * 0.5f;

    const Vec2 tangent =
      calculate_centerline_tangent(index);

    const Vec2 normal =
      make_vec2(
        -tangent.y,
        tangent.x
      );

    const Vec2 normal_offset =
      multiply_vec2(
        normal,
        half_width
      );

    const Vec2 left =
      add_vec2(
        s_centerline[index],
        normal_offset
      );

    const Vec2 right =
      subtract_vec2(
        s_centerline[index],
        normal_offset
      );

    s_polygon_points[index] =
      vec2_to_gpoint_toward(
        left,
        s_centerline[index]
      );

    s_polygon_points[
      polygon_point_count - 1 - index
    ] = vec2_to_gpoint_toward(
      right,
      s_centerline[index]
    );
  }

  const GPoint minute_tip =
    vec2_to_gpoint(
      s_centerline[
        point_count - 1
      ]
    );

  s_polygon_points[
    point_count - 1
  ] = minute_tip;

  s_polygon_points[
    point_count
  ] = minute_tip;
}

/* ------------------------------------------------------------------------- */
/* Geometry cache                                                            */
/* ------------------------------------------------------------------------- */

static void invalidate_geometry(void) {
  s_geometry_state.valid =
    false;
}

static bool rebuild_geometry(
    GRect bounds,
    ClockAngles angles,
    uint16_t time_key
) {
  if (
    bounds.size.w <= 0 ||
    bounds.size.h <= 0
  ) {
    invalidate_geometry();
    return false;
  }

  const Vec2 center =
    make_vec2(
      bounds.origin.x +
        bounds.size.w * 0.5f,

      bounds.origin.y +
        bounds.size.h * 0.5f
    );

  const int16_t minimum_dimension =
    bounds.size.w < bounds.size.h
      ? bounds.size.w
      : bounds.size.h;

  const float maximum_radius =
    minimum_dimension * 0.5f;

  const CenterlineResult centerline_result =
    build_centerline(
      center,
      maximum_radius,
      angles.hour,
      angles.minute
    );

  build_stroke_polygon();

  /* The point count depends only on the face radius and the body width, so
     this changes at most when they do. */
  s_path_info.num_points =
    (uint32_t)s_centerline_point_count * 2;

  if (s_stroke_path) {
    s_stroke_path->num_points =
      s_path_info.num_points;
  }

  s_geometry_state.bounds =
    bounds;

  s_geometry_state.time_key =
    time_key;

  s_geometry_state.pivot_index =
    centerline_result.pivot_index;

  s_geometry_state.valid =
    true;

  return true;
}

static bool ensure_geometry(GRect bounds) {
  const uint16_t time_key =
    get_current_time_key();

  if (
    s_geometry_state.valid &&
    grect_equal(
      &s_geometry_state.bounds,
      &bounds
    ) &&
    s_geometry_state.time_key ==
      time_key
  ) {
    return true;
  }

  return rebuild_geometry(
    bounds,
    get_current_clock_angles(),
    time_key
  );
}

static bool update_geometry_for_canvas(void) {
  if (!s_canvas_layer) {
    invalidate_geometry();
    return false;
  }

  const uint16_t time_key =
    get_current_time_key();

  return rebuild_geometry(
    layer_get_bounds(s_canvas_layer),
    get_current_clock_angles(),
    time_key
  );
}

/* ------------------------------------------------------------------------- */
/* Drawing                                                                   */
/* ------------------------------------------------------------------------- */

#if DRAW_MINUTE_PIXEL_CORE

static void draw_minute_pixel_core(
    GContext *context,
    uint8_t pivot_index
) {
  if (pivot_index >= s_centerline_point_count) {
    return;
  }

  graphics_context_set_antialiased(
    context,
    false
  );

  graphics_context_set_stroke_color(
    context,
    GColorWhite
  );

  graphics_context_set_stroke_width(
    context,
    1
  );

  GPoint previous =
    vec2_to_gpoint(
      s_centerline[pivot_index]
    );

  for (
      int index = pivot_index + 1;
      index < s_centerline_point_count;
      ++index
  ) {
    const GPoint current =
      vec2_to_gpoint(
        s_centerline[index]
      );

    if (!gpoint_equal(&current, &previous)) {
      graphics_draw_line(
        context,
        previous,
        current
      );
    }

    previous =
      current;
  }

  graphics_draw_pixel(
    context,
    previous
  );

  graphics_context_set_antialiased(
    context,
    true
  );
}

#endif

static void canvas_update_proc(
    Layer *layer,
    GContext *context
) {
  const GRect bounds =
    layer_get_bounds(layer);

  graphics_context_set_fill_color(
    context,
    GColorBlack
  );

  graphics_fill_rect(
    context,
    bounds,
    0,
    GCornerNone
  );

  if (
    !ensure_geometry(bounds) ||
    !s_stroke_path
  ) {
    return;
  }

  graphics_context_set_antialiased(
    context,
    true
  );

  graphics_context_set_fill_color(
    context,
    GColorWhite
  );

  gpath_draw_filled(
    context,
    s_stroke_path
  );

#if DRAW_ANTIALIASED_OUTLINE
  graphics_context_set_stroke_color(
    context,
    GColorWhite
  );

  graphics_context_set_stroke_width(
    context,
    1
  );

  gpath_draw_outline(
    context,
    s_stroke_path
  );
#endif

#if DRAW_MINUTE_PIXEL_CORE
  draw_minute_pixel_core(
    context,
    s_geometry_state.pivot_index
  );
#endif
}

/* ------------------------------------------------------------------------- */
/* Time                                                                      */
/* ------------------------------------------------------------------------- */

static bool read_local_time(
    time_t timestamp,
    struct tm *result
) {
  const struct tm *local_time =
    localtime(&timestamp);

  if (!local_time) {
    APP_LOG(
      APP_LOG_LEVEL_ERROR,
      "Failed to obtain local time"
    );

    return false;
  }

  *result =
    *local_time;

  return true;
}

static bool read_current_system_time(void) {
  return read_local_time(
    time(NULL),
    &s_current_time
  );
}

static void time_did_change(void) {
  if (!s_canvas_layer) {
    invalidate_geometry();
    return;
  }

  if (update_geometry_for_canvas()) {
    layer_mark_dirty(
      s_canvas_layer
    );
  }
}

#if ENABLE_DEBUG_TIME

static bool read_adjusted_debug_time(void) {
  const time_t adjusted_timestamp =
    time(NULL) +
    (time_t)s_debug_offset_minutes *
    60;

  return read_local_time(
    adjusted_timestamp,
    &s_current_time
  );
}

static void advance_debug_time(int minutes) {
  s_debug_offset_minutes +=
    minutes;

  if (!read_adjusted_debug_time()) {
    return;
  }

  time_did_change();
}

static void minute_click_handler(
    ClickRecognizerRef recognizer,
    void *context
) {
  (void)recognizer;
  (void)context;

  advance_debug_time(1);
}

static void hour_click_handler(
    ClickRecognizerRef recognizer,
    void *context
) {
  (void)recognizer;
  (void)context;

  advance_debug_time(60);
}

static void click_config_provider(void *context) {
  (void)context;

  window_single_click_subscribe(
    BUTTON_ID_UP,
    minute_click_handler
  );

  window_single_click_subscribe(
    BUTTON_ID_DOWN,
    hour_click_handler
  );
}

#endif

static void tick_handler(
    struct tm *tick_time,
    TimeUnits units_changed
) {
  (void)units_changed;

  if (!tick_time) {
    return;
  }

#if ENABLE_DEBUG_TIME
  if (!read_adjusted_debug_time()) {
    return;
  }
#else
  s_current_time =
    *tick_time;
#endif

  time_did_change();
}

/* ------------------------------------------------------------------------- */
/* Window                                                                    */
/* ------------------------------------------------------------------------- */

static void main_window_load(Window *window) {
  Layer *window_layer =
    window_get_root_layer(window);

  if (!window_layer) {
    APP_LOG(
      APP_LOG_LEVEL_ERROR,
      "Failed to obtain root layer"
    );

    return;
  }

  s_canvas_layer =
    layer_create(
      layer_get_bounds(window_layer)
    );

  if (!s_canvas_layer) {
    APP_LOG(
      APP_LOG_LEVEL_ERROR,
      "Failed to create canvas layer"
    );

    return;
  }

  layer_set_update_proc(
    s_canvas_layer,
    canvas_update_proc
  );

  layer_add_child(
    window_layer,
    s_canvas_layer
  );

  if (update_geometry_for_canvas()) {
    layer_mark_dirty(
      s_canvas_layer
    );
  }
}

static void main_window_unload(Window *window) {
  (void)window;

  if (s_canvas_layer) {
    layer_destroy(
      s_canvas_layer
    );

    s_canvas_layer =
      NULL;
  }

  invalidate_geometry();
}

/* ------------------------------------------------------------------------- */
/* Settings                                                                  */
/* ------------------------------------------------------------------------- */

#define SETTINGS_PERSIST_KEY 1

static uint8_t clamp_setting(
    int32_t value,
    int32_t minimum,
    int32_t maximum
) {
  return (uint8_t)(
    value < minimum
      ? minimum
      : (value > maximum ? maximum : value)
  );
}

/* Out-of-range values, from an old phone page or an old stored record, are
   pulled into range rather than rejected. */
static Settings clamped_settings(Settings settings) {
  settings.version =
    SETTINGS_VERSION;

  settings.stroke_weight =
    clamp_setting(
      settings.stroke_weight,
      STROKE_WEIGHT_MIN,
      STROKE_WEIGHT_MAX
    );

  settings.minute_tip_half_px =
    clamp_setting(
      settings.minute_tip_half_px,
      MINUTE_TIP_HALF_PX_MIN,
      MINUTE_TIP_HALF_PX_MAX
    );

  settings.minute_length_percent =
    clamp_setting(
      settings.minute_length_percent,
      MINUTE_LENGTH_PERCENT_MIN,
      MINUTE_LENGTH_PERCENT_MAX
    );

  settings.hour_length_percent =
    clamp_setting(
      settings.hour_length_percent,
      HOUR_LENGTH_PERCENT_MIN,
      HOUR_LENGTH_PERCENT_MAX
    );

  return settings;
}

static void load_settings(void) {
  if (!persist_exists(SETTINGS_PERSIST_KEY)) {
    return;
  }

  Settings stored;

  if (
    persist_read_data(
      SETTINGS_PERSIST_KEY,
      &stored,
      sizeof(stored)
    ) != (int)sizeof(stored) ||
    stored.version != SETTINGS_VERSION
  ) {
    return;
  }

  s_settings =
    clamped_settings(stored);
}

/* A setting arrives as a number from a slider or as text from a list. */
static bool read_setting(
    DictionaryIterator *iterator,
    uint32_t key,
    int32_t *value
) {
  const Tuple *tuple =
    dict_find(iterator, key);

  if (!tuple) {
    return false;
  }

  switch (tuple->type) {
    case TUPLE_CSTRING:
      *value =
        atoi(tuple->value->cstring);
      return true;

    case TUPLE_INT:
    case TUPLE_UINT:
      if (tuple->length == 1) {
        *value =
          tuple->type == TUPLE_INT
            ? tuple->value->int8
            : tuple->value->uint8;
      } else if (tuple->length == 2) {
        *value =
          tuple->type == TUPLE_INT
            ? tuple->value->int16
            : tuple->value->uint16;
      } else {
        *value =
          tuple->type == TUPLE_INT
            ? tuple->value->int32
            : (int32_t)tuple->value->uint32;
      }
      return true;

    default:
      return false;
  }
}

static void inbox_received_handler(
    DictionaryIterator *iterator,
    void *context
) {
  Settings incoming =
    s_settings;

  int32_t value;

  if (read_setting(iterator, MESSAGE_KEY_StrokeWeight, &value)) {
    incoming.stroke_weight =
      clamp_setting(value, 0, 255);
  }

  if (read_setting(iterator, MESSAGE_KEY_MinuteTip, &value)) {
    incoming.minute_tip_half_px =
      clamp_setting(value, 0, 255);
  }

  if (read_setting(iterator, MESSAGE_KEY_MinuteLength, &value)) {
    incoming.minute_length_percent =
      clamp_setting(value, 0, 255);
  }

  if (read_setting(iterator, MESSAGE_KEY_HourLength, &value)) {
    incoming.hour_length_percent =
      clamp_setting(value, 0, 255);
  }

  s_settings =
    clamped_settings(incoming);

  persist_write_data(
    SETTINGS_PERSIST_KEY,
    &s_settings,
    sizeof(s_settings)
  );

  invalidate_geometry();

  if (s_canvas_layer) {
    layer_mark_dirty(
      s_canvas_layer
    );
  }
}

/* ------------------------------------------------------------------------- */
/* Lifecycle                                                                 */
/* ------------------------------------------------------------------------- */

static bool init(void) {
  s_geometry_state = (GeometryState) {
    .bounds = GRectZero,
    .time_key = 0,
    .pivot_index = 0,
    .valid = false
  };

  s_tick_timer_subscribed =
    false;

#if ENABLE_DEBUG_TIME
  s_debug_offset_minutes =
    0;
#endif

  initialize_solver_workspace();

  load_settings();

  app_message_register_inbox_received(
    inbox_received_handler
  );

  app_message_open(
    128,
    64
  );

  if (!read_current_system_time()) {
    s_current_time = (struct tm) {
      .tm_hour = 0,
      .tm_min = 0
    };
  }

  s_stroke_path =
    gpath_create(&s_path_info);

  if (!s_stroke_path) {
    APP_LOG(
      APP_LOG_LEVEL_ERROR,
      "Failed to create stroke path"
    );

    return false;
  }

  s_main_window =
    window_create();

  if (!s_main_window) {
    APP_LOG(
      APP_LOG_LEVEL_ERROR,
      "Failed to create main window"
    );

    return false;
  }

  window_set_background_color(
    s_main_window,
    GColorBlack
  );

#if ENABLE_DEBUG_TIME
  window_set_click_config_provider(
    s_main_window,
    click_config_provider
  );
#endif

  window_set_window_handlers(
    s_main_window,
    (WindowHandlers) {
      .load = main_window_load,
      .unload = main_window_unload
    }
  );

  tick_timer_service_subscribe(
    MINUTE_UNIT,
    tick_handler
  );

  s_tick_timer_subscribed =
    true;

  window_stack_push(
    s_main_window,
    false
  );

  return true;
}

static void deinit(void) {
  app_message_deregister_callbacks();

  if (s_tick_timer_subscribed) {
    tick_timer_service_unsubscribe();

    s_tick_timer_subscribed =
      false;
  }

  if (s_main_window) {
    window_destroy(
      s_main_window
    );

    s_main_window =
      NULL;
  }

  /*
   * Defensive cleanup if initialization or window loading failed
   * before normal ownership teardown completed.
   */
  if (s_canvas_layer) {
    layer_destroy(
      s_canvas_layer
    );

    s_canvas_layer =
      NULL;
  }

  if (s_stroke_path) {
    gpath_destroy(
      s_stroke_path
    );

    s_stroke_path =
      NULL;
  }

  invalidate_geometry();
}

int main(void) {
  if (!init()) {
    deinit();
    return 1;
  }

  app_event_loop();
  deinit();

  return 0;
}