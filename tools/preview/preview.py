#!/usr/bin/env python3
"""Animated preview of the face: a few times, each held, wiped left to right.

Every frame is the watch's own drawing (raster.gather, firmware rasterizer, the
settings defaults in main.c). The wipe blends the two faces across a soft edge,
so its in-between frames carry greys the watch never shows; the held frames are
exact.

    python3 preview.py                      # out/preview-emery.gif, out/preview-gabbro.gif
    python3 preview.py --times 10:10,3:30 --scale 2 --board gabbro
"""

from __future__ import annotations

import argparse
import os

import gifwriter
import raster

GREYS = (0, 85, 170, 255)          # the four levels the watch draws
TIMES = "10:10,3:30,5:05,8:20"
HOLD_CENTISECONDS = 200
WIPE_CENTISECONDS = 50
WIPE_FRAMES = 10                   # in-between frames, 5 cs each; browsers slow frames under 2 cs
EDGE_FRACTION = 0.15               # width of the wipe's soft edge, of the face width


def smoothstep(t: float) -> float:
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


def grey_rows(frame) -> list[list[int]]:
    return [[GREYS[level] for level in row] for row in raster.as_levels(frame)]


def wipe(old: list[list[int]], new: list[list[int]], progress: float) -> list[list[int]]:
    """`new` revealed from the left: full up to the edge, blended across it."""
    width = len(old[0])
    edge = max(1.0, EDGE_FRACTION * width)
    front = smoothstep(progress) * (width + edge)    # the edge's leading side
    weights = [min(1.0, max(0.0, (front - x) / edge)) for x in range(width)]
    return [[round(o + (n - o) * w) for o, n, w in zip(old_row, new_row, weights)]
            for old_row, new_row in zip(old, new)]


def scaled(rows: list[list[int]], scale: int) -> bytes:
    out = bytearray()
    for row in rows:
        line = bytes(value for value in row for _ in range(scale))
        out += line * scale
    return bytes(out)


def write_animation(path, width, height, frames, delays):
    """gifwriter.write_gif with a delay per frame; palette index = grey value."""
    palette = [(v, v, v) for v in range(256)]
    with open(path, "wb") as handle:
        handle.write(b"GIF89a")
        handle.write(width.to_bytes(2, "little") + height.to_bytes(2, "little"))
        handle.write(bytes((0xF7, 0, 0)))
        for r, g, b in palette:
            handle.write(bytes((r, g, b)))
        handle.write(b"\x21\xFF\x0BNETSCAPE2.0\x03\x01\x00\x00\x00")   # loop
        for indices, delay in zip(frames, delays):
            handle.write(b"\x21\xF9\x04\x04" + delay.to_bytes(2, "little") + b"\x00\x00")
            handle.write(b"\x2C" + bytes(4) + width.to_bytes(2, "little")
                         + height.to_bytes(2, "little") + b"\x00")
            handle.write(bytes((8,)))
            handle.write(gifwriter.lzw_compress(indices))
        handle.write(b"\x3B")


def parse_times(text: str) -> list[tuple[int, int]]:
    times = []
    for item in text.split(","):
        hour, minute = (int(v) for v in item.split(":"))
        times.append((hour % 12 or 12, minute))
    return times


def build(board: str, times, scale: int, path: str) -> None:
    faces = [grey_rows(f) for f in raster.gather(times=times, board=board)]
    height, width = len(faces[0]), len(faces[0][0])
    frames, delays = [], []
    for index, face in enumerate(faces):
        frames.append(scaled(face, scale))
        delays.append(HOLD_CENTISECONDS)
        following = faces[(index + 1) % len(faces)]
        if len(faces) > 1:
            for step in range(1, WIPE_FRAMES + 1):
                progress = step / (WIPE_FRAMES + 1)
                frames.append(scaled(wipe(face, following, progress), scale))
                delays.append(WIPE_CENTISECONDS // WIPE_FRAMES)
    write_animation(path, width * scale, height * scale, frames, delays)
    seconds = sum(delays) / 100
    print(f"{path}: {width * scale}x{height * scale}, {len(frames)} frames, "
          f"{seconds:.1f} s loop")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--times", default=TIMES, help="h:mm list, comma separated")
    parser.add_argument("--board", choices=("emery", "gabbro", "both"), default="both")
    parser.add_argument("--scale", type=int, default=1, help="pixel repeat; 1 is native")
    args = parser.parse_args()
    times = parse_times(args.times)
    os.makedirs("out", exist_ok=True)
    boards = ("emery", "gabbro") if args.board == "both" else (args.board,)
    for board in boards:
        suffix = f"@{args.scale}x" if args.scale != 1 else ""
        build(board, times, args.scale, f"out/preview-{board}{suffix}.gif")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
