# -*- coding: utf-8 -*-
"""The content of the deep OpenEXR files of this directory, and what the deep nodes must make of them.

make_deep_files.py writes the files from samples_a() and samples_b(); the tests (Tests/gui/headless_deep_nodes.py,
Tests/gui/test_deep_viewer.py) compute what they expect with flatten(), flatten_plain() and holdout(). No dependency.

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


def flatten_plain(samples):
    """The (r, g, b, a) of a pixel: its samples from the nearest to the farthest, each whole over the ones behind
    (DeepToImage without "Volumetric composition")."""
    out = [0.0, 0.0, 0.0, 0.0]
    transparency = 1.0
    for _front, _back, rgba in sorted(samples, key=lambda s: (s[0], s[1])):
        for c in range(4):
            out[c] += rgba[c] * transparency
        transparency *= 1.0 - rgba[3]
    return tuple(out)


def flatten(samples):
    """The (r, g, b, a) of a pixel, the samples with a thickness being volumes of uniform density ("Interpreting
    OpenEXR Deep Pixels"): what the deep nodes show. Between two depths where a sample starts or ends, the volumes
    that are there are mixed; the samples without thickness are surfaces between those slices.
    The same as flatten_plain() when no samples overlap."""
    import math
    depths = sorted(set(d for s in samples for d in s[:2]))
    pieces = []     # (front, back, rgba), in the order of the composition
    for i, depth in enumerate(depths):
        pieces.extend(s for s in samples if s[0] == depth and s[1] == depth)
        if i + 1 == len(depths):
            break
        end = depths[i + 1]
        inside = [s for s in samples if s[1] > s[0] and s[0] <= depth and s[1] >= end]
        if not inside:
            continue
        opaque = [s for s in inside if s[2][3] >= 1.0]
        if opaque:
            pieces.append((depth, end, tuple(sum(s[2][c] for s in opaque) / len(opaque) for c in range(4))))
            continue
        # optical depth of each volume in the slice, and its colour per unit of optical depth
        total, colour, transparency = 0.0, [0.0, 0.0, 0.0], 1.0
        for front, back, rgba in inside:
            share = (end - depth) / (back - front)
            u = -math.log1p(-rgba[3]) * share
            total += u
            transparency *= math.exp(-u)
            for c in range(3):
                # rgba / alpha is the colour of the volume; with no alpha the sample only emits light
                colour[c] += rgba[c] / rgba[3] * u if rgba[3] > 0 else rgba[c] * share
        alpha = 1.0 - transparency
        scale = alpha / total if total > 0 else 1.0
        pieces.append((depth, end, tuple(v * scale for v in colour) + (alpha,)))
    out = [0.0, 0.0, 0.0, 0.0]
    transparency = 1.0
    for _front, _back, rgba in pieces:
        for c in range(4):
            out[c] += rgba[c] * transparency
        transparency *= 1.0 - rgba[3]
    return tuple(out)


def constant(rgba, front, back, count):
    """The samples of a pixel of a DeepConstant: count slices between front and back that together are rgba."""
    alpha = 1.0 - (1.0 - rgba[3]) ** (1.0 / count)
    scale = alpha / rgba[3]
    step = (back - front) / float(count)
    return [(front + step * i, front + step * (i + 1), tuple(v * scale for v in rgba[:3]) + (alpha,))
            for i in range(count)]


def crop_z(samples, near, far, keep_outside=False):
    """DeepCrop: the samples whose front is in [near, far], or the others."""
    return [s for s in samples if (near <= s[0] <= far) != keep_outside]


def recolor(samples, pixel, target_alpha=False):
    """DeepRecolor: the samples with the colour of pixel (premultiplied r, g, b, a) shared in proportion to their
    alpha; with target_alpha their alpha is changed so that together they have the alpha of pixel."""
    import math
    if not samples:
        return []
    deep_alpha = 1.0
    for s in samples:
        deep_alpha *= 1.0 - s[2][3]
    deep_alpha = 1.0 - deep_alpha
    alphas = [s[2][3] for s in samples]
    if target_alpha and pixel[3] != deep_alpha:
        if 0.0 < deep_alpha < 1.0 and pixel[3] < 1.0:
            power = math.log(1.0 - pixel[3]) / math.log(1.0 - deep_alpha)
            alphas = [1.0 - (1.0 - a) ** power for a in alphas]
        else:
            alphas = [1.0 - (1.0 - pixel[3]) ** (1.0 / len(samples))] * len(samples)
    out = []
    for (front, back, _rgba), a in zip(samples, alphas):
        if pixel[3] > 0:
            out.append((front, back, tuple(v / pixel[3] * a for v in pixel[:3]) + (a,)))
        else:
            out.append((front, back, tuple(v / len(samples) for v in pixel[:3]) + (a,)))
    return out


def _split(sample, depths):
    """The parts of a sample cut at the depths strictly inside it: a part has the alpha 1 - (1 - alpha)^share."""
    front, back, rgba = sample
    cuts = [d for d in sorted(set(depths)) if front < d < back]
    if not cuts:
        return [sample]
    out = []
    edges = [front] + cuts + [back]
    for part_front, part_back in zip(edges[:-1], edges[1:]):
        share = (part_back - part_front) / (back - front)
        alpha = min(max(rgba[3], 0.0), 1.0)
        if alpha >= 1.0:
            part_alpha, scale = 1.0, 1.0
        elif alpha <= 0.0:
            part_alpha, scale = 0.0, share
        else:
            part_alpha = 1.0 - (1.0 - alpha) ** share
            scale = part_alpha / alpha
        out.append((part_front, part_back, tuple(v * scale for v in rgba[:3]) + (part_alpha,)))
    return out


def holdout(main, holders):
    """The legacy holdout of DeepMerge: the samples of main, split at the depths of holders. A part is multiplied
    by the transparency of the holders in front of it (a surface at the depth of a surface is not in front of it),
    by a share of the transparency of a volume that a surface is in, and where a part and a volume fill the same
    depths both are uniform densities."""
    import math
    depths = [d for h in holders for d in (h[0], h[1])]
    out = []
    for sample in main:
        for front, back, rgba in _split(sample, depths):
            volume = back > front
            before, density, hidden = 1.0, 0.0, False
            for h_front, h_back, h_rgba in holders:
                a = min(max(h_rgba[3], 0.0), 1.0)
                if not h_back > h_front:
                    if (h_front <= front) if volume else (h_front < front):
                        before *= 1.0 - a
                elif h_back <= front:
                    before *= 1.0 - a
                elif h_front < (back if volume else front):
                    if a >= 1.0:
                        hidden = True
                        break
                    u = -math.log1p(-a)
                    before *= math.exp(-u * (front - h_front) / (h_back - h_front))
                    if volume:
                        density += u * (back - front) / (h_back - h_front)
            alpha = min(max(rgba[3], 0.0), 1.0)
            if hidden:
                ratio = 0.0
            elif density <= 0.0 or alpha >= 1.0:
                ratio = before
            elif alpha <= 0.0:
                ratio = before * -math.expm1(-density) / density
            else:
                own = -math.log1p(-alpha)
                ratio = before * own / (own + density) * -math.expm1(-(own + density)) / alpha
            if ratio > 0.0 or not holders:
                out.append((front, back, tuple(v * ratio for v in rgba)))
    return sorted(out, key=lambda smp: (smp[0], smp[1]))