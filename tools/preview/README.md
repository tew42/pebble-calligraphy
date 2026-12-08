# Preview harness

Draws the watchface on the host exactly as the watch does, and checks `main.c`
against its design. Python 3 standard library plus a C compiler; no numpy, PIL
or cairo.

```sh
cd tools/preview
python3 check_raster.py    # the renderer reproduces the firmware, bit for bit
python3 check_c_pivot.py   # main.c's pivot rule is D1 as designed
python3 check_profile.py   # main.c's sampling, widths and drawing are as designed
python3 check_c_build.py   # the geometry compiles standalone; cost per rebuild
python3 render.py && ./shot.sh raster-face   # look at the face
python3 preview.py          # store preview GIFs, both watches, into out/
```

Run the four checks after any change to `src/c/main.c`. `check_profile.py`
transcribes the profile as designed, so when the profile changes on purpose it
changes with it.

## How it works

- `extract.py` cuts the geometry half out of `../../src/c/main.c` (everything
  before the geometry cache), drops `<pebble.h>`, and compiles it with a small
  stub and a driver that prints the centerline, the widths and the integer
  polygon. `#define` overrides and text patches apply to the extracted copy
  only; `main.c` is never written to. `extract.gather` is the light vector path,
  with libm trigonometry.
- `raster.py` links the same extraction against the **firmware's own
  rasterizer**, copied under `vendor/pebbleos` (Apache-2.0, pinned commit in
  `vendor/pebbleos/PROVENANCE.md`, refreshed with `vendor/pebbleos/fetch.sh`),
  through the host glue in `raster/` (`shim/` for the Pebble surface the
  firmware expects, `replay.h` for the watchface's four draw passes). It returns
  framebuffers: one GColor8 per pixel, four grey levels. The trigonometry is
  the firmware's table too; libm would move pixels in some frames.
  `raster.render_polygons` draws polygons built in Python through the same
  passes.
- `polygon.py` rebuilds the stroke polygon from a centerline and widths the way
  `build_stroke_polygon` does, for drawing a width profile that is not yet in
  `main.c`.
- `render.py`, `svgcanvas.py`, `shot.sh`: the face at 1:1 and magnified, one rect
  per device pixel, as SVG; `shot.sh` rasterizes SVGs to PNG with the
  pre-installed Chromium (`CHROME=` overrides). Output goes to `out/`, which is
  not committed.
- `preview.py`: the animated preview. Every time with every stroke:background
  pair (default 10:10, 3:30, 5:05, 8:20 in white on black), each held 2 s,
  with a 0.5 s soft-edged wipe from the left between them, looping; `--times`,
  `--colors`, `--board`, `--scale`, `--name`. The color set:
  `python3 preview.py --times 10:10 --colors ffffff:000000,000000:ffffff,ffaa00:0000aa,aa0000:ffffaa,ffffaa:005555,000055:ffaa55 --name colors`
- `gifwriter.py`: a standard-library PNG decoder (used to read the firmware's
  reference images) and GIF encoder.

## What the checks guarantee

- `check_raster.py`: ten groups. The palette has exactly four levels; the fill
  erodes a pixel and does not antialias vertical or 45-degree edges; the 1 px
  outline goes hard at horizontal, vertical and 45 degrees; the firmware's five
  `gpath` fill test images are reproduced with 0 differing pixels; gabbro
  builds; the drawn ink lands exactly on the polygon's bounds; and a polygon
  built in Python from the C's own widths draws pixel-identically to the C.
  It was also matched against ten emulator captures, 0 of 456,000 pixels
  different (docs/stroke-design.md, section 2); those captures are not committed.
- `check_c_pivot.py`: `calculate_pivot_point`, lifted verbatim and compiled,
  against the D1 formula over 720 positions in six stem configurations.
- `check_profile.py`: the designed sampling, width profile and outline
  rounding evaluated in Python against `main.c`'s sample counts and swell
  spacing (exact), widths (within float32) and drawing (pixel-identical), on
  all 720 minutes on emery and gabbro at their default settings, at wider
  minute tips, and at the corners of each watch's settings range.
- `check_c_build.py`: the geometry path compiles on its own; square roots and
  divisions per rebuild, desktop time, and a checksum.

The design record, including what each retired study did, is
`docs/stroke-design.md`.
