#!/usr/bin/env python3
"""Independent fixed-point, static two-tap motion model (not a timing test).
Both taps refer to the same source frame. Model ideal half-weight luminance
rather than DS RGB555 rounding. Rectangle centroid/area are proxies, not
perceptual scores. Use the same 256x170 viewport for all Fit candidates.
"""
import math
from functools import lru_cache

VIEWS = {
    "nearest": ((128, 128),),
    "seamless": ((127, 120), (128, 135)),
    "smooth-light": ((112, 112), (144, 144)),
    "smooth-balanced": ((96, 96), (160, 160)),
    "smooth-strong": ((64, 64), (192, 192)),
}

@lru_cache(None)
def moment(length, step, ref, start, size):
    points = [i for i in range(length) if start <= (i * step + ref) // 256 < start + size]
    return len(points), sum(points)

def shape(taps, x, y, size):
    area = mx = my = 0
    for rx, ry in taps:
        nx, sx = moment(256, 240, rx, x, size)
        ny, sy = moment(170, 241, ry, y, size)
        area += nx * ny
        mx += sx * ny
        my += sy * nx
    return mx / area, my / area, area / len(taps)

def scores(taps, dx, dy):
    err = []
    # 30x32 start positions across multiple sampling phases, at each
    # of three object sizes and four speeds. No clipping at edges.
    for size in (8, 16, 32):
        for speed in (1, 2, 3, 4):
            ex, ey = dx * speed * 256 / 240, dy * speed * 256 / 241
            for x in range(24, 54):
                for y in range(24, 56):
                    a = shape(taps, x, y, size)
                    b = shape(taps, x + dx * speed, y + dy * speed, size)
                    err.append((b[0] - a[0] - ex) ** 2 + (b[1] - a[1] - ey) ** 2)
    return math.sqrt(sum(err) / len(err))

if __name__ == "__main__":
    print("Model motion RMS error in output pixels (11520 cases per direction)")
    print(f"{'mode':20} {'horizontal':>12} {'vertical':>12} {'diagonal':>12}")
    for name, taps in VIEWS.items():
        rms = [scores(taps, dx, dy) for dx, dy in ((1, 0), (0, 1), (1, 1))]
        print(f"{name:20} " + " ".join(f"{v:12.4f}" for v in rms))
