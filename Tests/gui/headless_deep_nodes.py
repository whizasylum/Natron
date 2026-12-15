# -*- coding: utf-8 -*-
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2026 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****


"""Headless test: the deep nodes (DeepRead, DeepMerge, DeepToImage, DeepFromImage, DeepConstant, DeepCrop, DeepHoldout,
DeepColorCorrect, DeepExpression, DeepReformat, DeepRecolor, DeepTransform, DeepWrite) on the deep OpenEXR files of
Tests/data/deep.

Skipped without the PFM reader and writer of openfx-io (set OFX_PLUGIN_PATH), or without an OpenColorIO
configuration for the writer (set OCIO). NATRON_TEST_DEEP_DATA is the directory of the files (set by
Tests/CMakeLists.txt).

Each case is rendered to a PFM file, whose red, green and blue are compared at every pixel with what
deep_samples.py (in the directory of the files) computes from the samples:

    read_a        DeepRead deepA.####.exr (deep scan lines), at frames 1 and 2: a deep node gives its samples
                  flattened to the nodes that read an image; frame 3, after the last one, is frame 2
    read_b        DeepRead deepB.0001.exr (deep tiles)
    to_image      DeepRead A -> Dot -> DeepToImage: the deep data goes through a Dot
    combine       DeepMerge(B: A, A: B), combine: the samples of both
    holdout       DeepMerge(B: B, A: A), holdout: the samples of B, held out by those of A in front of them
    disabled      the same DeepMerge, disabled: the samples of its input B
    group         DeepRead A -> Group(Input -> Dot -> Output) -> DeepToImage
    from_image    Read gradient.pfm -> DeepFromImage (Z 15): the image, one opaque sample per pixel
    image_in_a    DeepMerge(A, that DeepFromImage): the gradient behind the samples of A nearer than 15 and in front
                  of the others; the image is asked by a deep node that another node renders
    combine_plain that DeepMerge -> DeepToImage without "Volumetric composition": each sample whole
    const_in_a    DeepMerge(A, DeepConstant of 4 slices from depth 12 to 20): the samples of A are inside the slices
    crop_z, crop_z_outside, crop_znear, crop_bbox, crop_bbox_outside   DeepCrop of that merge
    combine_three DeepMerge of A, B and the DeepConstant
    holdout_node, holdout_node_volume, holdout_node_image_0, holdout_node_image_1   DeepHoldout: B by A, A by the
                  DeepConstant, A by the image (and with "Compute occluded samples")
    color_correct, color_correct_legacy   DeepColorCorrect of A, master and ranges together
    expression, expression_in_b   DeepExpression of A (colour, alpha and depths), alone and merged with B; an
                  expression that cannot be read makes the render fail
    reformat_flip, reformat_half_double   DeepReformat of A: flipped, and halved then doubled
    recolor, recolor_target, recolor_in_b   DeepRecolor(A, the gradient): alone, with the alpha of the image, and
                  merged with B
    transform, transform_in_a   DeepTransform of B (pixels and depths), alone and merged with A
    written, written_holdout, written_image   DeepWrite then DeepRead of its files: the same samples
    image_far     the same with Z animated: 15 at frame 1, 100 (behind everything) at frame 2
    reloaded      holdout again, after the project is saved, closed and loaded

Then the errors: a file that is missing, a file that is not deep, and an image node connected to a deep input
all make the render fail, with a message on the node.
"""

import os
import struct
import sys
import tempfile

import natronheadless

DATA = os.environ.get("NATRON_TEST_DEEP_DATA", "").replace("\\", "/")
sys.path.insert(0, DATA)

TOLERANCE = 1e-6


def deep_read(app, pattern, first, last):
    node = app.createNode("fr.inria.built-in.DeepRead")
    natronheadless.check(node is not None, "no DeepRead node")
    node.getParam("filename").set(pattern if os.path.isabs(pattern) else DATA + "/" + pattern)
    node.getParam("firstFrame").set(first)
    node.getParam("lastFrame").set(last)
    return node


def make_write(app, source, path):
    write = app.createNode("fr.inria.built-in.Write")
    natronheadless.check(write is not None, "no Write node")
    natronheadless.check(write.connectInput(0, source), "the Write node cannot be connected")
    write.getParam("filename").set(path)
    natronheadless.set_option(write, "encodingPluginChoice", "fr.inria.openfx.WritePFM")
    natronheadless.set_option(write, "outputComponents", "RGB")
    # the file has the format of the deep files, not the one of the project
    natronheadless.set_option(write, "formatType", "input")
    write.getParam("ocioOutputSpace").set(write.getParam("ocioInputSpace").get())
    return write


def gradient(x, y, ds):
    """The opaque colour of the pixel (x, y) of the image given to DeepFromImage (y = 0 at the bottom)."""
    return ((x + 1) / (ds.WIDTH + 1.), (y + 1) / (ds.HEIGHT + 1.), 0.5, 1.0)


def write_gradient(path, ds):
    """Writes gradient() as an RGB PFM file of the size of the deep files (little-endian floats, bottom row first)."""
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1.0\n" % (ds.WIDTH, ds.HEIGHT))
        for y in range(ds.HEIGHT):
            for x in range(ds.WIDTH):
                f.write(struct.pack("<3f", *gradient(x, y, ds)[:3]))


def check_pixels(ds, name, path, expected):
    """Compares the PFM file path with expected(x, y) -> (r, g, b, a) at every pixel of the display window."""
    natronheadless.check_rendered(path)
    points = [(x, y) for y in range(ds.HEIGHT) for x in range(ds.WIDTH)]
    pixels = natronheadless.read_pfm_pixels(path, points)
    lit = 0
    for (x, y), pixel in zip(points, pixels):
        want = expected(x, y)[:3]
        lit += 1 if max(want) > 0 else 0
        for c in range(3):
            natronheadless.check(abs(pixel[c] - want[c]) <= TOLERANCE,
                                 "%s: pixel (%d, %d) is %r, expected %r" % (name, x, y, pixel, want))
    # the comparison means something: the expected image is not black
    natronheadless.check(lit > 20, "%s: only %d pixels of the expected image are not black" % (name, lit))
    print("%s: %d pixels as expected, %d of them not black" % (name, len(points), lit))


def render_case(app, ds, out, name, node, expected, frame=1):
    path = "%s/%s.%04d.pfm" % (out, name, frame)
    write = make_write(app, node, "%s/%s.####.pfm" % (out, name))
    app.render(write, frame, frame)
    check_pixels(ds, "%s at frame %d" % (name, frame), path, expected)
    write.destroy()


def render_fails(app, out, name, node, message):
    """The render of node writes nothing, and node (or what is named in message) says why."""
    path = "%s/%s.0001.pfm" % (out, name)
    write = make_write(app, node, "%s/%s.####.pfm" % (out, name))
    app.render(write, 1, 1)
    natronheadless.check(not os.path.isfile(path), "%s: a file was rendered" % name)
    write.destroy()
    print("%s: the render failed, as expected (%s)" % (name, message))


def deep_nodes(app):
    """The test: raises Skipped if it cannot run here."""
    natronheadless.require_plugins("fr.inria.openfx.WritePFM", "fr.inria.openfx.ReadPFM")
    natronheadless.check(os.path.isfile(DATA + "/deepA.0001.exr"), "NATRON_TEST_DEEP_DATA is not the directory of the deep files")
    import deep_samples as ds

    with tempfile.TemporaryDirectory(prefix="natron_deep_nodes_", ignore_cleanup_errors=True) as tmp:
        out = tmp.replace("\\", "/")
        a = deep_read(app, "deepA.####.exr", 1, 2)
        a.setScriptName("A")
        b = deep_read(app, "deepB.0001.exr", 1, 1)
        b.setScriptName("B")

        for frame, read_frame in ((1, 1), (2, 2), (3, 2)):
            render_case(app, ds, out, "read_a", a, lambda x, y, f=read_frame: ds.flatten(ds.samples_a(x, y, f)), frame)
        render_case(app, ds, out, "read_b", b, lambda x, y: ds.flatten(ds.samples_b(x, y)))

        dot = app.createNode("fr.inria.built-in.Dot")
        dot.connectInput(0, a)
        to_image = app.createNode("fr.inria.built-in.DeepToImage")
        natronheadless.check(to_image.connectInput(0, dot), "DeepToImage cannot be connected to a Dot")
        render_case(app, ds, out, "to_image", to_image, lambda x, y: ds.flatten(ds.samples_a(x, y, 1)))

        combine = app.createNode("fr.inria.built-in.DeepMerge")
        combine.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        combine.connectInput(0, a)
        combine.connectInput(1, b)
        render_case(app, ds, out, "combine", combine,
                    lambda x, y: ds.flatten(ds.samples_a(x, y, 1) + ds.samples_b(x, y)))

        hold = app.createNode("fr.inria.built-in.DeepMerge")
        hold.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        hold.setScriptName("Hold")
        natronheadless.set_option(hold, "operation", "holdout")
        hold.connectInput(0, b)
        hold.connectInput(1, dot)
        held = app.createNode("fr.inria.built-in.DeepToImage")
        held.setScriptName("Held")
        held.connectInput(0, hold)

        def held_out(x, y):
            return ds.flatten(ds.holdout(ds.samples_b(x, y), ds.samples_a(x, y, 1)))

        render_case(app, ds, out, "holdout", held, held_out)
        # the holdout does something here: it is not the image of B alone
        natronheadless.check(any(held_out(x, y) != ds.flatten(ds.samples_b(x, y))
                                 for x in range(ds.WIDTH) for y in range(ds.HEIGHT)),
                             "the samples of A hold nothing out in B: the test files do not test the holdout")

        hold.getParam("disableNode").set(True)
        render_case(app, ds, out, "disabled", held, lambda x, y: ds.flatten(ds.samples_b(x, y)))
        hold.getParam("disableNode").set(False)

        group = app.createNode("fr.inria.built-in.Group")
        group_in = app.createNode("fr.inria.built-in.Input", -1, group)
        group_dot = app.createNode("fr.inria.built-in.Dot", -1, group)
        group_out = app.createNode("fr.inria.built-in.Output", -1, group)
        group_dot.connectInput(0, group_in)
        group_out.connectInput(0, group_dot)
        group.connectInput(0, a)
        after_group = app.createNode("fr.inria.built-in.DeepToImage")
        after_group.connectInput(0, group)
        render_case(app, ds, out, "group", after_group, lambda x, y: ds.flatten(ds.samples_a(x, y, 1)))

        # an image in the deep data
        write_gradient(out + "/gradient.pfm", ds)
        image = app.createReader(out + "/gradient.pfm")
        natronheadless.check(image is not None, "no Read node for the gradient")
        image.getParam("ocioOutputSpace").set(image.getParam("ocioInputSpace").get())
        from_image = app.createNode("fr.inria.built-in.DeepFromImage")
        natronheadless.check(from_image.connectInput(0, image), "DeepFromImage cannot be connected to a Read")
        from_image.getParam("setZ").set(True)
        from_image.getParam("z").set(15)

        def image_sample(x, y, z=15.0):
            return [(z, z, gradient(x, y, ds))]

        render_case(app, ds, out, "from_image", from_image, lambda x, y: ds.flatten(image_sample(x, y)))
        in_a = app.createNode("fr.inria.built-in.DeepMerge")
        in_a.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        in_a.connectInput(0, a)
        in_a.connectInput(1, from_image)
        after_image = app.createNode("fr.inria.built-in.DeepToImage")
        after_image.connectInput(0, in_a)

        def image_in_a(x, y, frame=1, z=15.0):
            return ds.flatten(ds.samples_a(x, y, frame) + image_sample(x, y, z))

        render_case(app, ds, out, "image_in_a", after_image, image_in_a)
        # the gradient is not simply over or under A: some samples of A are nearer than 15, others farther
        near = sum(1 for x in range(ds.WIDTH) for y in range(ds.HEIGHT) for s in ds.samples_a(x, y, 1) if s[0] < 15)
        far = sum(1 for x in range(ds.WIDTH) for y in range(ds.HEIGHT) for s in ds.samples_a(x, y, 1) if s[0] > 15)
        natronheadless.check(near > 10 and far > 10, "the samples of A are not on both sides of the image (%d, %d)" % (near, far))
        z = from_image.getParam("z")
        z.setValueAtTime(15, 1)
        z.setValueAtTime(100, 2)
        render_case(app, ds, out, "image_far", after_image, lambda x, y: image_in_a(x, y, 2, 100.0), 2)
        z.removeAnimation()
        z.set(15)

        # each sample whole: not the same image, the samples of A and B overlap in depth
        plain = app.createNode("fr.inria.built-in.DeepToImage")
        plain.connectInput(0, combine)
        plain.getParam("volumetricComposition").set(False)

        def combined_plain(x, y):
            return ds.flatten_plain(ds.samples_a(x, y, 1) + ds.samples_b(x, y))

        render_case(app, ds, out, "combine_plain", plain, combined_plain)
        natronheadless.check(sum(1 for x in range(ds.WIDTH) for y in range(ds.HEIGHT)
                                 if max(abs(u - v) for u, v in zip(combined_plain(x, y), ds.flatten(
                                     ds.samples_a(x, y, 1) + ds.samples_b(x, y)))) > 0.01) >= 4,
                             "the samples of the test files do not overlap: the volumetric composition is not tested")

        # a constant cut in 4 slices, from 12 to 20: volumes that the samples of A cross
        colour = (0.125, 0.25, 0.0625, 0.5)
        const = app.createNode("fr.inria.built-in.DeepConstant")
        const.getParam("color").set(*colour)
        const.getParam("front").set(12)
        const.getParam("back").set(20)
        const.getParam("nsamples").set(4)
        in_const = app.createNode("fr.inria.built-in.DeepMerge")
        in_const.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        in_const.connectInput(0, a)
        in_const.connectInput(1, const)

        def a_in_const(x, y):
            return ds.samples_a(x, y, 1) + ds.constant(colour, 12.0, 20.0, 4)

        render_case(app, ds, out, "const_in_a", in_const, lambda x, y: ds.flatten(a_in_const(x, y)))
        natronheadless.check(max(abs(u - v) for u, v in zip(ds.flatten(ds.constant(colour, 12.0, 20.0, 4)), colour)) < 1e-12,
                             "the slices of a constant do not make its colour")
        natronheadless.check(sum(1 for x in range(ds.WIDTH) for y in range(ds.HEIGHT)
                                 if max(abs(u - v) for u, v in zip(ds.flatten(a_in_const(x, y)),
                                                                   ds.flatten_plain(a_in_const(x, y)))) > 0.001) > 40,
                             "the samples of A do not cross the constant: the volumetric composition is not tested")

        # DeepCrop
        crop = app.createNode("fr.inria.built-in.DeepCrop")
        crop.connectInput(0, in_const)
        crop.getParam("zNear").set(14)
        crop.getParam("zFar").set(19)
        render_case(app, ds, out, "crop_z", crop, lambda x, y: ds.flatten(ds.crop_z(a_in_const(x, y), 14, 19)))
        crop.getParam("keepOutsideZRange").set(True)
        render_case(app, ds, out, "crop_z_outside", crop,
                    lambda x, y: ds.flatten(ds.crop_z(a_in_const(x, y), 14, 19, True)))
        crop.getParam("keepOutsideZRange").set(False)
        crop.getParam("useZFar").set(False)
        render_case(app, ds, out, "crop_znear", crop, lambda x, y: ds.flatten(ds.crop_z(a_in_const(x, y), 14, 1e30)))
        crop.getParam("useZNear").set(False)
        crop.getParam("useBBox").set(True)
        crop.getParam("bboxBottomLeft").set(4, 2)
        crop.getParam("bboxTopRight").set(10, 7)

        def in_box(x, y):
            return 4 <= x < 10 and 2 <= y < 7

        render_case(app, ds, out, "crop_bbox", crop,
                    lambda x, y: ds.flatten(a_in_const(x, y)) if in_box(x, y) else (0.0, 0.0, 0.0, 0.0))
        crop.getParam("keepOutsideBBox").set(True)
        render_case(app, ds, out, "crop_bbox_outside", crop,
                    lambda x, y: (0.0, 0.0, 0.0, 0.0) if in_box(x, y) else ds.flatten(a_in_const(x, y)))

        # DeepMerge of three inputs
        three = app.createNode("fr.inria.built-in.DeepMerge")
        three.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        three.connectInput(0, a)
        three.connectInput(1, b)
        natronheadless.check(three.connectInput(2, const), "DeepMerge has no third input")
        render_case(app, ds, out, "combine_three", three, lambda x, y: ds.flatten(
            ds.samples_a(x, y, 1) + ds.samples_b(x, y) + ds.constant(colour, 12.0, 20.0, 4)))

        # DeepHoldout: what B, then A, give in the picture with the other one; A is inside the slices of the constant
        holdout_node = app.createNode("fr.inria.built-in.DeepHoldout")
        natronheadless.check(holdout_node is not None, "no DeepHoldout node")
        holdout_node.connectInput(0, b)
        holdout_node.connectInput(1, a)
        render_case(app, ds, out, "holdout_node", holdout_node,
                    lambda x, y: ds.held_out_picture(ds.samples_b(x, y), ds.samples_a(x, y, 1)))
        natronheadless.check(sum(1 for x in range(ds.WIDTH) for y in range(ds.HEIGHT)
                                 if max(abs(u - v) for u, v in zip(
                                     ds.held_out_picture(ds.samples_b(x, y), ds.samples_a(x, y, 1))[:3],
                                     ds.flatten(ds.samples_b(x, y))[:3])) > 0.01) >= 4,
                             "the samples of A hold nothing out in B: DeepHoldout is not tested")
        for i, node in enumerate((a, const)):
            holdout_node.disconnectInput(i)
            natronheadless.check(holdout_node.connectInput(i, node), "DeepHoldout cannot be connected again")
        render_case(app, ds, out, "holdout_node_volume", holdout_node,
                    lambda x, y: ds.held_out_picture(ds.samples_a(x, y, 1), ds.constant(colour, 12.0, 20.0, 4)))
        # the gradient is opaque, at 15: the samples of A that start nearer are whole, the others give nothing
        holdout_node.disconnectInput(1)
        natronheadless.check(holdout_node.connectInput(1, from_image), "DeepHoldout cannot be connected to DeepFromImage")
        for occluded in (False, True):
            holdout_node.getParam("computeOccludedSamples").set(occluded)
            render_case(app, ds, out, "holdout_node_image_%d" % occluded, holdout_node,
                        lambda x, y: ds.flatten([s for s in ds.samples_a(x, y, 1) if s[0] < 15]))

        # DeepColorCorrect: every range and the master, each sample alone (Legacy) and on the picture
        correct = app.createNode("fr.inria.built-in.DeepColorCorrect")
        natronheadless.check(correct is not None, "no DeepColorCorrect node")
        correct.connectInput(0, a)
        settings = {"master": {"gain": 1.2, "contrast": 1.1}, "shadows": {"gamma": 0.7, "offset": 0.02},
                    "midtones": {"saturation": 0.5}, "highlights": {"contrast": 1.3}}
        for group_name, controls in settings.items():
            for control, value in controls.items():
                correct.getParam(group_name.capitalize() + control.capitalize()).set(value, value, value, value)
        render_case(app, ds, out, "color_correct", correct,
                    lambda x, y: ds.color_correct_picture(ds.samples_a(x, y, 1), settings))
        correct.getParam("legacy").set(True)
        render_case(app, ds, out, "color_correct_legacy", correct,
                    lambda x, y: ds.flatten(ds.color_correct_legacy(ds.samples_a(x, y, 1), settings)))
        # the values of A are in the three ranges
        ranges = [0, 0, 0]
        for x in range(ds.WIDTH):
            for y in range(ds.HEIGHT):
                for _front, _back, rgba in ds.samples_a(x, y, 1):
                    lum = 0.2125 * rgba[0] + 0.7154 * rgba[1] + 0.0721 * rgba[2]
                    ranges[0 if lum < 0.09 else (2 if lum > 0.5 else 1)] += 1
        natronheadless.check(ranges[0] > 4 and ranges[1] > 4, "the samples of A are not in the shadows and the midtones: %r" % ranges)

        # DeepExpression: every expression reads the sample that comes in; a temporary variable; x, y, the depths
        expression = app.createNode("fr.inria.built-in.DeepExpression")
        natronheadless.check(expression is not None, "no DeepExpression node")
        expression.connectInput(0, a)
        for name, text in (("tempName0", "k"), ("tempExpr0", "g + b"), ("exprR", "g"), ("exprG", "r > 0.3 ? r * 0.5 : min(r, 0.1)"),
                           ("exprB", "k * 2 + x / 64 + pow(y, 2) / 1000"), ("exprA", "clamp(a * 1.5)"),
                           ("exprFront", "deep.back + 1"), ("exprBack", "deep.front + 30 - frame")):
            expression.getParam(name).set(text)

        def expressed(x, y):
            out = []
            for front, back, (r, g, b, alpha) in ds.samples_a(x, y, 1):
                out.append((back + 1, front + 30 - 1, (g, r * 0.5 if r > 0.3 else min(r, 0.1),
                                                       (g + b) * 2 + x / 64.0 + y ** 2 / 1000.0, min(max(alpha * 1.5, 0.0), 1.0))))
            return out

        render_case(app, ds, out, "expression", expression, lambda x, y: ds.flatten(expressed(x, y)))
        # the new depths are those of the samples: in front of B or behind it
        expression_in_b = app.createNode("fr.inria.built-in.DeepMerge")
        expression_in_b.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        expression_in_b.connectInput(0, b)
        expression_in_b.connectInput(1, expression)
        render_case(app, ds, out, "expression_in_b", expression_in_b,
                    lambda x, y: ds.flatten(ds.samples_b(x, y) + expressed(x, y)))
        expression.getParam("exprR").set("g +")
        render_fails(app, out, "expression_error", expression, "the expression is not complete")
        expression.getParam("exprR").set("nothing * 2")
        render_fails(app, out, "expression_unknown_name", expression, "a name that is not known")
        expression.getParam("exprR").set("g")

        # DeepReformat: whole pixels are moved. A flip sends the row y to the row HEIGHT - y (the corner of the pixel
        # is what is moved): the row 0 goes out of the format.
        reformat = app.createNode("fr.inria.built-in.DeepReformat")
        natronheadless.check(reformat is not None, "no DeepReformat node")
        reformat.connectInput(0, a)
        natronheadless.set_option(reformat, "reformatType", "scale")
        reformat.getParam("flip").set(True)
        render_case(app, ds, out, "reformat_flip", reformat,
                    lambda x, y: ds.flatten(ds.samples_a(x, ds.HEIGHT - y, 1)) if y >= 1 else (0.0, 0.0, 0.0, 0.0))
        # half the size, then twice the size: a pixel in two is left out, then each one is repeated. The data of A
        # is in [2, 14) x [1, 9): halved, the row 0 of the result has no pixel of the input at or before it and takes
        # the first one (the row 1 of A).
        reformat.getParam("flip").set(False)
        reformat.getParam("scale").set(0.5, 0.5)
        double = app.createNode("fr.inria.built-in.DeepReformat")
        double.connectInput(0, reformat)
        natronheadless.set_option(double, "reformatType", "scale")
        double.getParam("scale").set(2, 2)

        def half_double(x, y):
            if not (2 <= x < 13 and 0 <= y < 9):
                return (0.0, 0.0, 0.0, 0.0)
            row = y // 2
            return ds.flatten(ds.samples_a(2 * (x // 2), 1 if row == 0 else 2 * row, 1))

        render_case(app, ds, out, "reformat_half_double", double, half_double)

        # DeepRecolor: the samples of A with the colour of the gradient
        recolor = app.createNode("fr.inria.built-in.DeepRecolor")
        recolor.connectInput(0, a)
        natronheadless.check(recolor.connectInput(1, image), "DeepRecolor cannot be connected to a Read")
        render_case(app, ds, out, "recolor", recolor,
                    lambda x, y: ds.flatten(ds.recolor(ds.samples_a(x, y, 1), gradient(x, y, ds))))
        recolor.getParam("targetInputAlpha").set(True)
        # the gradient is opaque: where A has samples, the image itself
        render_case(app, ds, out, "recolor_target", recolor,
                    lambda x, y: gradient(x, y, ds) if ds.samples_a(x, y, 1) else (0.0, 0.0, 0.0, 0.0))
        natronheadless.check(all(max(abs(u - v) for u, v in zip(
            ds.flatten(ds.recolor(ds.samples_a(x, y, 1), gradient(x, y, ds), True)), gradient(x, y, ds))) < 1e-9
            for x in range(ds.WIDTH) for y in range(ds.HEIGHT) if ds.samples_a(x, y, 1)),
            "recolor() with the alpha of the image does not give the image")
        # and then merged with B: the samples keep their depths
        recolor.getParam("targetInputAlpha").set(False)
        recolored_in_b = app.createNode("fr.inria.built-in.DeepMerge")
        recolored_in_b.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        recolored_in_b.connectInput(0, b)
        recolored_in_b.connectInput(1, recolor)
        render_case(app, ds, out, "recolor_in_b", recolored_in_b, lambda x, y: ds.flatten(
            ds.samples_b(x, y) + ds.recolor(ds.samples_a(x, y, 1), gradient(x, y, ds))))

        # DeepTransform: B moved by (3, -2) pixels and its depths by * 0.5 + 6 (18.25 -> 15.125, 12.5 - 13 ->
        # 12.25 - 12.5), then merged with A
        move = app.createNode("fr.inria.built-in.DeepTransform")
        move.connectInput(0, b)
        move.getParam("translate").set(3, -2, 6)
        move.getParam("zScale").set(0.5)

        def moved_b(x, y):
            return [(f * 0.5 + 6, k * 0.5 + 6, rgba) for f, k, rgba in ds.samples_b(x - 3, y + 2)]

        render_case(app, ds, out, "transform", move, lambda x, y: ds.flatten(moved_b(x, y)))
        moved_in_a = app.createNode("fr.inria.built-in.DeepMerge")
        moved_in_a.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        moved_in_a.connectInput(0, a)
        moved_in_a.connectInput(1, move)
        render_case(app, ds, out, "transform_in_a", moved_in_a,
                    lambda x, y: ds.flatten(ds.samples_a(x, y, 1) + moved_b(x, y)))

        # DeepWrite: the merge of A and B written and read again, frames 1 and 2 (A changes, B does not)
        deep_write = app.createNode("fr.inria.built-in.DeepWrite")
        deep_write.connectInput(0, combine)
        deep_write.getParam("filename").set(out + "/written.####.exr")
        deep_write.getParam("firstFrame").set(1)
        deep_write.getParam("lastFrame").set(2)
        deep_write.getParam("writeFiles").trigger()
        for frame in (1, 2):
            natronheadless.check(os.path.isfile(out + "/written.%04d.exr" % frame), "DeepWrite wrote no frame %d" % frame)
        written = deep_read(app, out + "/written.####.exr", 1, 2)
        for frame in (1, 2):
            render_case(app, ds, out, "written", written,
                        lambda x, y, f=frame: ds.flatten(ds.samples_a(x, y, f) + ds.samples_b(x, y)), frame)
        # the samples themselves are the same, not only their sum: held out by B, as the samples of the merge are
        held_written = app.createNode("fr.inria.built-in.DeepMerge")
        held_written.getParam("legacy").set(True)   # the model of deep_samples.py: whole samples
        held_written.connectInput(0, written)
        held_written.connectInput(1, b)
        held_written.getParam("operation").set(1)
        render_case(app, ds, out, "written_holdout", held_written, lambda x, y: ds.flatten(ds.holdout(
            ds.samples_a(x, y, 1) + ds.samples_b(x, y), ds.samples_b(x, y))))
        # with an image upstream: asked from the button, not from a render
        deep_write.disconnectInput(0)
        natronheadless.check(deep_write.connectInput(0, in_a), "DeepWrite cannot be connected again")
        z.set(16)       # a depth never rendered: nothing of it is in a cache
        deep_write.getParam("filename").set(out + "/written_image.####.exr")
        deep_write.getParam("lastFrame").set(1)
        deep_write.getParam("writeFiles").trigger()
        natronheadless.check(os.path.isfile(out + "/written_image.0001.exr"), "DeepWrite wrote no file with an image upstream")
        written_image = deep_read(app, out + "/written_image.####.exr", 1, 1)
        render_case(app, ds, out, "written_image", written_image, lambda x, y: image_in_a(x, y, 1, 16.0))
        z.set(15)

        # the errors
        missing = deep_read(app, "no_such_file.####.exr", 1, 1)
        render_fails(app, out, "missing_file", missing, "the file is not there")
        not_deep = app.createNode("fr.inria.built-in.DeepRead")
        flat = out + "/read_b.0001.pfm"
        not_deep.getParam("filename").set(flat)
        render_fails(app, out, "not_a_deep_file", not_deep, "the file is not a deep OpenEXR file")
        if "net.sf.openfx.Invert" in natronheadless.natron.getPluginIDs():
            invert = app.createNode("net.sf.openfx.Invert")
            invert.connectInput(0, a)
            wrong = app.createNode("fr.inria.built-in.DeepToImage")
            wrong.connectInput(0, invert)
            render_fails(app, out, "image_into_deep", wrong, "Invert does not output deep data")
            for node in (wrong, invert):
                node.destroy()
        for node in (missing, not_deep):
            node.destroy()

        # the project saved and loaded renders the same
        project = out + "/deep.ntp"
        app.saveProjectAs(project)
        app.resetProject()
        loaded = app.loadProject(project)
        natronheadless.check(loaded is not None, "the project was not loaded")
        held = loaded.getNode("Held")
        natronheadless.check(held is not None, "no node Held in the project loaded")
        natronheadless.check(loaded.getNode("Hold").getParam("operation").getOption(loaded.getNode("Hold").getParam("operation").get()) == "holdout",
                             "the operation of the DeepMerge was not loaded")
        render_case(loaded, ds, out, "reloaded", held, held_out)
        loaded.resetProject()


natronheadless.run(deep_nodes)
