# -*- coding: utf-8 -*-
"""The content of the deep OpenEXR files of this directory, and what the deep nodes must make of them.

make_deep_files.py writes the files from samples_a() and samples_b(); the tests (Tests/gui/headless_deep_nodes.py,
Tests/gui/test_deep_viewer.py) compute what they expect with flatten() and holdout(). No dependency.

    deepA.0001.exr, deepA.0002.exr  deep scan lines, 0 to 4 samples per pixel, not sorted by depth in the file
    deepB.0001.exr                  deep tiles (8x4), 0 to 2 samples per pixel

Coordinates are those of Natron: x from the left, y from the bottom of the display window. The display window is
WIDTH x HEIGHT, and the files have data in DATA_X1 <= x < DATA_X2, DATA_Y1 <= y < DATA_Y2 only.
"""

WIDTH, HEIGHT = 16, 12
DATA_X1, DATA_Y1, DATA_X2, DATA_Y2 = 2, 1, 14, 9


def samples_a(x, y, frame):
    """The samples of pixel (x, y) of deepA at frame: a list of (front, back, (r, g, b, a)), premultiplied."""
    if not (DATA_X1 <= x < DATA_X2 and DATA_Y1 <= y < DATA_Y2):
        return []
    out = []
    for s in range((x * 3 + y * 5 + frame) % 5):
        z = 10.0 + ((x * 7 + y * 13 + s * 29 + frame * 3) % 17)   # not sorted
        a = 0.25 + 0.125 * ((x + s) % 4)
        out.append((z, z + 0.5, (0.75 * a, 0.125 * (s + 1) * a, (y % 8) / 8.0 * a, a)))
    return out


def samples_b(x, y, frame=1):
    """The samples of pixel (x, y) of deepB."""
    if not (DATA_X1 <= x < DATA_X2 and DATA_Y1 <= y < DATA_Y2):
        return []
    out = []
    if (x // 4 + y // 4) % 2 == 0:
        out.append((18.25, 18.25, (0.0625, 0.5, 0.125, 0.625)))
    if x % 3 == 0:
        out.append((12.5, 13.0, (0.125, 0.125, 0.25, 0.375)))
    return out


def flatten(samples):
    """The (r, g, b, a) of a pixel: its samples from the nearest to the farthest, each over the ones behind."""
    out = [0.0, 0.0, 0.0, 0.0]
    transparency = 1.0
    for _front, _back, rgba in sorted(samples, key=lambda s: (s[0], s[1])):
        for c in range(4):
            out[c] += rgba[c] * transparency
        transparency *= 1.0 - rgba[3]
    return tuple(out)


def holdout(main, holders):
    """The samples of main, each multiplied by the transparency of the samples of holders strictly in front."""
    out = []
    for front, back, rgba in main:
        transparency = 1.0
        for holder_front, _holder_back, holder_rgba in holders:
            if holder_front < front:
                transparency *= 1.0 - holder_rgba[3]
        out.append((front, back, tuple(v * transparency for v in rgba)))
    return out
