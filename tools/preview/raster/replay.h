/* The watchface's four draw passes, in one place.
 *
 * The watch clears the window to black, then canvas_update_proc in
 * src/c/main.c draws an antialiased filled path, an antialiased 1 px outline
 * of the same path, and a hard 1 px minute core with antialiasing switched
 * off. main.c relies on the context's defaults (antialiased, 1 px stroke);
 * this sets them explicitly, to the same values. Nothing is re-derived.
 *
 * It lives in a header shared by both drivers -- the one that gets its geometry
 * from main.c and the one that gets an arbitrary polygon on stdin -- so the two
 * cannot drift into replaying the passes differently.
 */
#pragma once

#include "gtypes.h"
#include "gpath.h"
#include "gcontext.h"
#include "graphics.h"

//! Same rounding as main.c's round_coordinate: half away from zero.
static inline GPoint replay_round(float x, float y) {
  return GPoint(x >= 0.0f ? (int16_t)(x + 0.5f) : (int16_t)(x - 0.5f),
                y >= 0.0f ? (int16_t)(y + 0.5f) : (int16_t)(y - 0.5f));
}

//! `core` runs from the pivot to the minute tip; consecutive duplicates are
//! skipped, exactly as canvas_update_proc's core loop does.
/* The default colors; a study can pass others, e.g.
   -DREPLAY_STROKE='(GColor){.argb = 0xF4}'. */
#ifndef REPLAY_BACKGROUND
#define REPLAY_BACKGROUND GColorBlack
#endif
#ifndef REPLAY_STROKE
#define REPLAY_STROKE GColorWhite
#endif

static void replay_passes(GContext *ctx, GPoint *polygon, uint32_t polygon_count,
                          const GPoint *core, int core_count) {
  GPathInfo info = { .num_points = polygon_count, .points = polygon };
  GPath *path = gpath_create(&info);

  /* pass 1 -- the background */
  graphics_context_set_fill_color(ctx, REPLAY_BACKGROUND);
  graphics_fill_rect(ctx, &ctx->dest_bitmap.bounds);

  /* pass 2 -- the filled stroke */
  graphics_context_set_antialiased(ctx, true);
  graphics_context_set_fill_color(ctx, REPLAY_STROKE);
  gpath_draw_filled(ctx, path);

  /* pass 3 -- the antialiased outline that puts the eroded pixel back */
  graphics_context_set_stroke_color(ctx, REPLAY_STROKE);
  graphics_context_set_stroke_width(ctx, 1);
  gpath_draw_outline(ctx, path);

  gpath_destroy(path);

  /* pass 4 -- the hard one-pixel minute core */
  if (core_count > 0) {
    graphics_context_set_antialiased(ctx, false);
    graphics_context_set_stroke_color(ctx, REPLAY_STROKE);
    graphics_context_set_stroke_width(ctx, 1);
    GPoint previous = core[0];
    for (int i = 1; i < core_count; ++i) {
      if (!gpoint_equal(&core[i], &previous)) {
        graphics_draw_line(ctx, previous, core[i]);
      }
      previous = core[i];
    }
  }
}
