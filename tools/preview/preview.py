#!/usr/bin/env python3
"""Animated preview of the face: a few looks, each held, wiped left to right.

A look is a time and a color pair; the preview runs through every time with
every pair. Every held frame is the watch's own drawing (raster.gather,
firmware rasterizer, the settings defaults in main.c, the colors passed to the
harness's draw passes). The wipe blends two faces across a soft edge, so its
in-between frames carry colors the watch never shows.

    python3 preview.py                      # out/preview-emery.gif, out/preview-gabbro.gif
    python3 preview.py --times 10:10 --colors ffffff:000000,000000:ffffff --name colors
    python3 preview.py --times 10:10,3:30 --scale 2 --board gabbro
"""

from __future__ import annotations

import argparse
import os

import gifwriter
import raster

TIMES = "10:10,3:30,5:05,8:20"
COLORS = "ffffff:000000"           # stroke:background, as on the settings page
HOLD_CENTISECONDS = 200
WIPE_CENTISECONDS = 50
WIPE_FRAMES = 10                   # in-between frames, 5 cs each; browsers slow frames under 2 cs
EDGE_FRACTION = 0.15               # width of the wipe's soft edge, of the face width
BLEND_STEPS = (0, 16, 8, 4)        # wipe blends: exact (0), then coarser until a frame fits 256 colors


def smoothstep(t: float) -> float:
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


def argb8(hex_color: str) -> int:
    """0xRRGGBB to the watch's GColor8, as GColorFromHEX does."""
    value = int(hex_color, 16)
    return 0xC0 | (value >> 22 & 3) << 4 | (value >> 14 & 3) << 2 | (value >> 6 & 3)


def rgb_rows(frame) -> list[list[tuple[int, int, int]]]:
    width, height, buffer = frame["width"], frame["height"], frame["buffer"]
    return [[((b >> 4 & 3) * 85, (b >> 2 & 3) * 85, (b & 3) * 85)
             for b in buffer[y * width:(y + 1) * width]] for y in range(height)]


def faces_for(board: str, times, colors):
    faces = []
    for stroke, background in colors:
        flags = [f"-DREPLAY_STROKE=((GColor){{.argb={argb8(stroke)}}})",
                 f"-DREPLAY_BACKGROUND=((GColor){{.argb={argb8(background)}}})"]
        faces += [rgb_rows(f) for f in raster.gather(times=times, board=board,
                                                       extra_cflags=flags)]
    return faces


def wipe(old, new, progress: float, steps: int):
    """`new` revealed from the left: full up to the edge, blended across it."""
    width = len(old[0])
    edge = max(1.0, EDGE_FRACTION * width)
    front = smoothstep(progress) * (width + edge)    # the edge's leading side
    weights = [min(1.0, max(0.0, (front - x) / edge)) for x in range(width)]
    if steps:
        weights = [round(w * steps) / steps for w in weights]
    return [[o if w == 0 else n if w == 1 else
             tuple(round(a + (b - a) * w) for a, b in zip(o, n))
             for o, n, w in zip(old_row, new_row, weights)]
            for old_row, new_row in zip(old, new)]


def indexed(rows, scale: int):
    """The frame as palette indices, scaled, and its palette (at most 256)."""
    palette: dict = {}
    out = bytearray()
    for row in rows:
        line = bytes(palette.setdefault(c, len(palette)) for c in row for _ in range(scale))
        out += line * scale
    return bytes(out), list(palette)


def write_animation(path, width, height, frames, delays):
    """GIF89a, looping, a delay and a local color table per frame."""
    with open(path, "wb") as handle:
        handle.write(b"GIF89a")
        handle.write(width.to_bytes(2, "little") + height.to_bytes(2, "little"))
        handle.write(bytes((0x00, 0, 0)))                         # no global table
        handle.write(b"\x21\xFF\x0BNETSCAPE2.0\x03\x01\x00\x00\x00")   # loop
        for (indices, palette), delay in zip(frames, delays):
            handle.write(b"\x21\xF9\x04\x04" + delay.to_bytes(2, "little") + b"\x00\x00")
            handle.write(b"\x2C" + bytes(4) + width.to_bytes(2, "little")
                         + height.to_bytes(2, "little") + b"\x87")  # local table, 256
            for r, g, b in palette + [(0, 0, 0)] * (256 - len(palette)):
                handle.write(bytes((r, g, b)))
            handle.write(bytes((8,)))
            handle.write(gifwriter.lzw_compress(indices))
        handle.write(b"\x3B")


def parse_times(text: str) -> list[tuple[int, int]]:
    times = []
    for item in text.split(","):
        hour, minute = (int(v) for v in item.split(":"))
        times.append((hour % 12 or 12, minute))
    return times


def parse_colors(text: str) -> list[tuple[str, str]]:
    return [tuple(item.split(":")) for item in text.split(",")]


def build(board: str, times, colors, scale: int, path: str) -> None:
    faces = faces_for(board, times, colors)
    height, width = len(faces[0]), len(faces[0][0])
    frames, delays = [], []
    for index, face in enumerate(faces):
        frames.append(indexed(face, scale))
        delays.append(HOLD_CENTISECONDS)
        following = faces[(index + 1) % len(faces)]
        if len(faces) > 1:
            for step in range(1, WIPE_FRAMES + 1):
                progress = step / (WIPE_FRAMES + 1)
                for steps in BLEND_STEPS:
                    frame = indexed(wipe(face, following, progress, steps), scale)
                    if len(frame[1]) <= 256:
                        break
                else:
                    raise SystemExit(f"{path}: a wipe frame needs more than 256 colors")
                frames.append(frame)
                delays.append(WIPE_CENTISECONDS // WIPE_FRAMES)
    write_animation(path, width * scale, height * scale, frames, delays)
    seconds = sum(delays) / 100
    print(f"{path}: {width * scale}x{height * scale}, {len(frames)} frames, "
          f"{seconds:.1f} s loop")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--times", default=TIMES, help="h:mm list, comma separated")
    parser.add_argument("--colors", default=COLORS,
                        help="stroke:background pairs as rrggbb, comma separated")
    parser.add_argument("--board", choices=("emery", "gabbro", "both"), default="both")
    parser.add_argument("--scale", type=int, default=1, help="pixel repeat; 1 is native")
    parser.add_argument("--name", default="preview", help="output file name prefix")
    args = parser.parse_args()
    times, colors = parse_times(args.times), parse_colors(args.colors)
    os.makedirs("out", exist_ok=True)
    boards = ("emery", "gabbro") if args.board == "both" else (args.board,)
    for board in boards:
        suffix = f"@{args.scale}x" if args.scale != 1 else ""
        build(board, times, colors, args.scale, f"out/{args.name}-{board}{suffix}.gif")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
