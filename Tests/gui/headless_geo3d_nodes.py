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


"""Headless test: the 3D nodes (Axis, Camera, Card, Sphere, ReadGeo, TransformGeo, Scene, Project3D, ScanlineRender).

Skipped without the PFM reader and writer of openfx-io (set OFX_PLUGIN_PATH), or without an OpenColorIO
configuration for the writer (set OCIO).

The picture is 64 x 36 and the image given to the objects is a gradient of that size. A camera with the default
lens (focal 50, horizontal aperture 24.576) sees a width of 1 at the distance 50 / 24.576: a card, whose width is
1, fills the picture exactly from there and the render is the image, pixel for pixel. Each case is rendered to a
PFM file whose red, green and blue are compared at every pixel with what is expected:

    card          Read -> Card -> ScanlineRender, Camera at that distance: the gradient
    parent_axis   the same with the camera at the origin of an Axis that is at that distance
    transform_geo the camera at the origin, the card moved away by a TransformGeo and its Axis
    moved_away    the card moved out of the picture by a TransformGeo: black
    disabled      that TransformGeo disabled: the gradient again (the geometry goes through a disabled node)
    dot           the card through a Dot
    background    a Card without an image, smaller, over the gradient as background: an opaque black
                  rectangle, on the pixels whose centre it covers
    scene         a Scene of the card and of that small card nearer to the camera: the same picture
    projection    Project3D of the gradient from the camera onto a Sphere: seen by the same camera, the gradient
                  where the sphere is and black around it
    animated      the small card moves between frame 1 and frame 2: the scene is not kept from a frame to the other
    motion_blur   that scene with 2 samples and a shutter of 1 frame: the mean of the scene at the frame plus a
                  quarter and plus three quarters; with nothing that moves, 4 samples are the scene
    look          the camera turned away, with the axis of the card on its look input: it turns to the card
    look_geo      the card moved to the side and turned by a TransformGeo whose look input is the camera
    matrix        the transform of the camera given as a matrix
    black_outside the card with a transparent border around its image: the same picture where the image is
    read_geo      a Wavefront .obj file that is the card (one face of four corners, indices from the end, no
                  normals): the gradient
    depth         the layer depth of the card that fills the picture: 1 / its distance to the camera everywhere
    vectors       the positions and the normals of the card instead of the colours; the motion vectors (distance,
                  velocity, classic) of a card that moves by 4, 2 pixels in the frame
    antialiasing  the left edge of the card at 0.4 pixel: the first column has the share of the samples of a pixel
                  that are in the card (3 of 5, 6 of 9, 9 of 13), the rest is the picture (filter impulse)
    reloaded      scene again, after the project is saved, closed and loaded
"""

import math
import os
import struct
import tempfile

import natronheadless

WIDTH, HEIGHT = 64, 36
DISTANCE = 50. / 24.576
TOLERANCE = 2e-5
PLUGIN = "fr.inria.built-in."


def gradient(x, y):
    """The colour of the pixel (x, y) of the image (y = 0 at the bottom)."""
    return ((x + 1) / (WIDTH + 1.), (y + 1) / (HEIGHT + 1.), 0.5)


def black(x, y):
    return (0., 0., 0.)


def write_gradient(path):
    with open(path, "wb") as f:
        f.write(b"PF\n%d %d\n-1.0\n" % (WIDTH, HEIGHT))
        for y in range(HEIGHT):
            for x in range(WIDTH):
                f.write(struct.pack("<3f", *gradient(x, y)))


def create(app, name, inputs=(), **params):
    node = app.createNode(PLUGIN + name)
    natronheadless.check(node is not None, "no %s node" % name)
    for i, source in enumerate(inputs):
        if source is not None:
            natronheadless.check(node.connectInput(i, source), "%s: input %d cannot be connected" % (name, i))
    for param, value in params.items():
        p = node.getParam(param)
        natronheadless.check(p is not None, "%s has no parameter %s" % (name, param))
        if isinstance(value, tuple):
            p.set(*value)
        else:
            p.set(value)
    return node


def make_write(app, source, path):
    write = create(app, "Write", [source])
    write.getParam("filename").set(path)
    natronheadless.set_option(write, "encodingPluginChoice", "fr.inria.openfx.WritePFM")
    natronheadless.set_option(write, "outputComponents", "RGB")
    natronheadless.set_option(write, "formatType", "input")
    write.getParam("ocioOutputSpace").set(write.getParam("ocioInputSpace").get())
    return write


def render_case(app, out, name, node, expected, frame=1, skip=None):
    """Renders node and compares every pixel with expected(x, y), but those for which skip(x, y) is true."""
    path = "%s/%s.%04d.pfm" % (out, name, frame)
    write = make_write(app, node, "%s/%s.####.pfm" % (out, name))
    app.render(write, frame, frame)
    natronheadless.check_rendered(path)
    points = [(x, y) for y in range(HEIGHT) for x in range(WIDTH) if skip is None or not skip(x, y)]
    for (x, y), pixel in zip(points, natronheadless.read_pfm_pixels(path, points)):
        want = expected(x, y)
        natronheadless.check(max(abs(pixel[c] - want[c]) for c in range(3)) <= TOLERANCE,
                             "%s at frame %d: pixel (%d, %d) is %r, expected %r" % (name, frame, x, y, pixel, want))
    write.destroy()
    print("%s at frame %d: %d pixels as expected" % (name, frame, len(points)))


def small_card_covers(x, y, offset=0.):
    """The pixels of a card of scale 0.25 that is 1 nearer to the camera than the card that fills the picture.

    offset: how far it is moved along x, in the units of the scene.
    """
    zoom = DISTANCE / (DISTANCE - 1.)
    half_w = 0.25 * zoom * WIDTH / 2.
    half_h = half_w * HEIGHT / WIDTH
    cx = WIDTH / 2. + offset * zoom * WIDTH
    return abs(x + 0.5 - cx) < half_w and abs(y + 0.5 - HEIGHT / 2.) < half_h


def side_axis_of(app, create):
    """An axis where the card of look_geo is."""
    return create(app, "Axis", translate=(1., 0., 0.))


def geo3d_nodes(app):
    """The test: raises Skipped if it cannot run here."""
    natronheadless.require_plugins("fr.inria.openfx.WritePFM", "fr.inria.openfx.ReadPFM")
    app.addFormat("geo3d %dx%d 1" % (WIDTH, HEIGHT))
    fmt = app.getProjectParam("outputFormat")
    options = [o for o in fmt.getOptions()]
    natronheadless.check(any(o.startswith("geo3d") for o in options), "the format of the project cannot be set")
    fmt.set([o.startswith("geo3d") for o in options].index(True))

    with tempfile.TemporaryDirectory(prefix="natron_geo3d_nodes_", ignore_cleanup_errors=True) as tmp:
        out = tmp.replace("\\", "/")
        write_gradient(out + "/gradient.pfm")
        image = app.createReader(out + "/gradient.pfm")
        natronheadless.check(image is not None, "no Read node")
        image.getParam("ocioOutputSpace").set(image.getParam("ocioInputSpace").get())

        card = create(app, "Card", [image])
        camera = create(app, "Camera", translate=(0., 0., DISTANCE))
        render = create(app, "ScanlineRender", [None, card, camera])
        render_case(app, out, "card", render, gradient)

        # the camera on an axis
        axis = create(app, "Axis", translate=(0., 0., DISTANCE))
        on_axis = create(app, "Camera", [axis])
        render.disconnectInput(2)
        render.connectInput(2, on_axis)
        render_case(app, out, "parent_axis", render, gradient)

        # the card moved instead
        away = create(app, "Axis", translate=(0., 0., -DISTANCE))
        moved = create(app, "TransformGeo", [card, away])
        still = create(app, "Camera")
        render.disconnectInput(1)
        render.connectInput(1, moved)
        render.disconnectInput(2)
        render.connectInput(2, still)
        render_case(app, out, "transform_geo", render, gradient)

        # out of the picture, then that node disabled
        render.disconnectInput(2)
        render.connectInput(2, camera)
        away.getParam("translate").set(10., 0., 0.)
        render_case(app, out, "moved_away", render, black)
        moved.getParam("disableNode").set(True)
        render_case(app, out, "disabled", render, gradient)
        moved.getParam("disableNode").set(False)

        dot = create(app, "Dot", [card])
        render.disconnectInput(1)
        render.connectInput(1, dot)
        render_case(app, out, "dot", render, gradient)

        # an object without an image is black and opaque; the background is under the scene
        small = create(app, "Card", uniform_scale=0.25, translate=(0., 0., 1.))
        small.setScriptName("Small")
        natronheadless.check(small.getParam("image_aspect") is not None, "Card has no image_aspect")

        def with_small(x, y, offset=0.):
            return black(x, y) if small_card_covers(x, y, offset) else gradient(x, y)

        natronheadless.check(sum(small_card_covers(x, y) for x in range(WIDTH) for y in range(HEIGHT)) == 32 * 18,
                             "the small card is not where the test thinks")
        over_bg = create(app, "ScanlineRender", [image, small, camera])
        render_case(app, out, "background", over_bg, with_small)

        scene = create(app, "Scene", [card, small])
        render.disconnectInput(1)
        render.connectInput(1, scene)
        render.setScriptName("Render")
        render_case(app, out, "scene", render, with_small)

        # a projection seen by the camera that projects
        projection = create(app, "Project3D", [image, camera])
        sphere = create(app, "Sphere", [projection], radius=0.5, rows=40, columns=40)
        projected = create(app, "ScanlineRender", [None, sphere, camera])
        # the radius of the sphere in the picture, in pixels; its outline is made of straight faces
        radius = 0.5 / math.sqrt(DISTANCE * DISTANCE - 0.25) * DISTANCE * WIDTH

        def from_centre(x, y):
            return math.hypot(x + 0.5 - WIDTH / 2., y + 0.5 - HEIGHT / 2.)

        natronheadless.check(any(from_centre(x, y) > radius + 1 for x in range(WIDTH) for y in range(HEIGHT)),
                             "the sphere fills the picture: the test does not see its outline")
        render_case(app, out, "projection", projected,
                    lambda x, y: gradient(x, y) if from_centre(x, y) < radius else black(x, y),
                    skip=lambda x, y: abs(from_centre(x, y) - radius) <= 1.)

        # animated: every frame has its own scene
        translate = small.getParam("translate")
        translate.setValueAtTime(0., 1, 0)
        translate.setValueAtTime(0.1, 2, 0)
        render_case(app, out, "animated", render, with_small, 1)
        render_case(app, out, "animated", render, lambda x, y: with_small(x, y, 0.1), 2)
        natronheadless.check(any(small_card_covers(x, y) != small_card_covers(x, y, 0.1)
                                 for x in range(WIDTH) for y in range(HEIGHT)), "the card does not move in the picture")

        # motion blur: the mean of the scene at the times of the samples; the images are those of the frame
        render.getParam("samples").set(2)
        render.getParam("shutter").set(1.)

        def blurred(x, y):
            a, b = with_small(x, y, 0.025), with_small(x, y, 0.075)
            return tuple((a[c] + b[c]) / 2. for c in range(3))

        natronheadless.check(any(small_card_covers(x, y, 0.025) != small_card_covers(x, y, 0.075)
                                 for x in range(WIDTH) for y in range(HEIGHT)), "the two samples are the same picture")
        render_case(app, out, "motion_blur", render, blurred, 1)
        translate.removeAnimation(0)
        translate.set(0., 0., 1.)
        render.getParam("samples").set(4)
        render_case(app, out, "motion_blur_still", render, with_small, 1)
        render.getParam("samples").set(1)

        # look inputs
        origin = create(app, "Axis")
        turned = create(app, "Camera", [None, origin], translate=(0., 0., DISTANCE), rotate=(0., 90., 30.))
        looking = create(app, "ScanlineRender", [None, card, turned])
        render_case(app, out, "look", looking, gradient)
        turned.disconnectInput(1)
        render_case(app, out, "look_away", looking, black)
        # a card at the side, turned towards a camera that looks at it: the gradient, from further away
        side = create(app, "TransformGeo", [card, None, camera], translate=(1., 0., 0.))
        side_camera = create(app, "Camera", [None, side_axis_of(app, create)], translate=(0., 0., DISTANCE))
        seen = create(app, "ScanlineRender", [None, side, side_camera])
        far = math.hypot(1., DISTANCE) / DISTANCE
        natronheadless.check(far > 1.05, "the card is not further away")

        def smaller(x, y):
            inside = abs(x + 0.5 - WIDTH / 2.) < WIDTH / 2. / far - 1 and abs(y + 0.5 - HEIGHT / 2.) < HEIGHT / 2. / far - 1
            outside = abs(x + 0.5 - WIDTH / 2.) > WIDTH / 2. / far + 1 or abs(y + 0.5 - HEIGHT / 2.) > HEIGHT / 2. / far + 1
            return inside, outside

        path = "%s/look_geo.0001.pfm" % out
        write = make_write(app, seen, "%s/look_geo.####.pfm" % out)
        app.render(write, 1, 1)
        natronheadless.check_rendered(path)
        points = [(x, y) for y in range(HEIGHT) for x in range(WIDTH)]
        lit = 0
        for (x, y), pixel in zip(points, natronheadless.read_pfm_pixels(path, points)):
            inside, outside = smaller(x, y)
            if inside:
                # the blue of the gradient is 0.5 everywhere
                natronheadless.check(abs(pixel[2] - 0.5) < 1e-4, "look_geo: pixel (%d, %d) is %r" % (x, y, pixel))
                lit += 1
            elif outside:
                natronheadless.check(max(pixel) == 0., "look_geo: pixel (%d, %d) is %r, expected black" % (x, y, pixel))
        natronheadless.check(lit > 500, "look_geo: only %d pixels in the card" % lit)
        write.destroy()
        print("look_geo: the card faces the camera, %d pixels" % lit)

        # the matrix of a transform
        by_matrix = create(app, "Camera", useMatrix=True, matrix34=DISTANCE, translate=(5., 5., 5.))
        with_matrix = create(app, "ScanlineRender", [None, card, by_matrix])
        render_case(app, out, "matrix", with_matrix, gradient)

        # a border around the image of the card: the same picture where the image is
        bordered = create(app, "Card", [image], black_outside=True)
        with_border = create(app, "ScanlineRender", [None, bordered, camera])
        render_case(app, out, "black_outside", with_border, gradient)

        # an object read from a file: the card
        half = 0.5 * HEIGHT / WIDTH
        with open(out + "/card.obj", "w") as f:
            f.write("# the card\no card\nv -0.5 %r 0\nv 0.5 %r 0\nv 0.5 %r 0\nv -0.5 %r 0\n" % (-half, -half, half, half))
            f.write("vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\ng face\nf -4/-4 -3/-3 -2/-2 -1/-1\n")
        from_file = create(app, "ReadGeo", [image])
        from_file.getParam("file").set(out + "/card.obj")
        read_render = create(app, "ScanlineRender", [None, from_file, camera])
        render_case(app, out, "read_geo", read_render, gradient)
        read_render.destroy()
        from_file.destroy()

        # the layer depth: 1 / the distance
        natronheadless.require_plugins("net.sf.openfx.ShufflePlugin")
        from_depth = app.createNode("net.sf.openfx.ShufflePlugin")
        alone = create(app, "ScanlineRender", [None, create(app, "Card", [image]), camera])
        natronheadless.check(from_depth.connectInput(0, alone), "the Shuffle cannot be connected")
        if from_depth.getParam("setGBAFromR") is not None:
            from_depth.getParam("setGBAFromR").set(False)
        natronheadless.set_option(from_depth, "outputR", "B.depth.Z")
        write = make_write(app, from_depth, out + "/depth.####.pfm")
        app.render(write, 1, 1)
        natronheadless.check_rendered(out + "/depth.0001.pfm")
        points = [(x, y) for y in range(HEIGHT) for x in range(WIDTH)]
        for (x, y), pixel in zip(points, natronheadless.read_pfm_pixels(out + "/depth.0001.pfm", points)):
            natronheadless.check(abs(pixel[0] - 1. / DISTANCE) <= TOLERANCE,
                                 "depth: pixel (%d, %d) is %r, expected %r" % (x, y, pixel, 1. / DISTANCE))
        write.destroy()
        from_depth.destroy()
        print("depth: %d pixels at 1 / the distance" % len(points))

        # the positions instead of the colours: the card is 1 wide over the WIDTH pixels, at z = 0
        natronheadless.set_option(alone, "motion_vectors_type", "off")
        alone.getParam("output_shader_vectors").set(True)
        natronheadless.set_option(alone, "P_channel", "rgb")
        render_case(app, out, "position", alone,
                    lambda x, y: ((x + 0.5) / WIDTH - 0.5, (y + 0.5 - HEIGHT / 2.) / WIDTH, 0.))
        natronheadless.set_option(alone, "N_channel", "rgb")
        render_case(app, out, "normal", alone, lambda x, y: (0., 0., 1.))
        alone.getParam("output_shader_vectors").set(False)
        render_case(app, out, "vectors_off", alone, gradient)

        # the motion vectors: a card that is 4 pixels to the right and 2 up at frame 2; with a shutter of 2 frames
        # the vectors are measured over one frame
        moving_card = create(app, "Card", [image])
        translate = moving_card.getParam("translate")
        for dimension, pixels in ((0, 4.), (1, 2.)):
            translate.setValueAtTime(0., 1, dimension)
            translate.setValueAtTime(pixels / WIDTH, 2, dimension)
        moving_render = create(app, "ScanlineRender", [None, moving_card, camera], shutter=2.)
        from_motion = app.createNode("net.sf.openfx.ShufflePlugin")
        natronheadless.check(from_motion.connectInput(0, moving_render), "the Shuffle cannot be connected")
        if from_motion.getParam("setGBAFromR") is not None:
            from_motion.getParam("setGBAFromR").set(False)
        for kind, scale in (("distance", 1.), ("velocity", 1.), ("classic", 1.)):
            natronheadless.set_option(moving_render, "motion_vectors_type", kind)
            natronheadless.set_option(from_motion, "outputR", "B.forward.u")
            natronheadless.set_option(from_motion, "outputG", "B.forward.v")
            name = "motion_" + kind
            write = make_write(app, from_motion, "%s/%s.####.pfm" % (out, name))
            app.render(write, 1, 1)
            natronheadless.check_rendered("%s/%s.0001.pfm" % (out, name))
            points = [(x, y) for y in range(HEIGHT) for x in range(WIDTH)]
            for (x, y), pixel in zip(points, natronheadless.read_pfm_pixels("%s/%s.0001.pfm" % (out, name), points)):
                natronheadless.check(abs(pixel[0] - 4. * scale) <= 1e-3 and abs(pixel[1] - 2. * scale) <= 1e-3,
                                     "%s: pixel (%d, %d) is %r, expected %r" % (name, x, y, pixel[:2], (4. * scale, 2. * scale)))
            write.destroy()
            print("%s: %d pixels move by 4, 2" % (name, len(points)))
        from_motion.destroy()
        moving_render.destroy()
        moving_card.destroy()

        # the layers written together through a node that does nothing (a Blur of size 0, which processes the
        # colours and lets the other layers through) and through a Reformat (which processes all the layers):
        # each layer of the file is the layer of the render
        natronheadless.set_option(alone, "motion_vectors_type", "off")
        for through in ("net.sf.cimg.CImgBlur", "net.sf.openfx.Reformat"):
            if through not in natronheadless.natron.getPluginIDs():
                print("layers through %s: skipped, no such plug-in" % through)
                continue
            between = app.createNode(through)
            natronheadless.check(between.connectInput(0, alone), "%s cannot be connected" % through)
            if through.endswith("Reformat"):
                # the size of the input: nothing is resized
                natronheadless.set_option(between, "reformatType", "box")
                between.getParam("boxSize").set(WIDTH, HEIGHT)
            name = "layers_" + through.split(".")[-1]
            layers = create(app, "Write", [between])
            layers.getParam("filename").set("%s/%s.####.exr" % (out, name))
            natronheadless.set_option(layers, "formatType", "input")
            natronheadless.set_option(layers, "partSplitting", "single")
            natronheadless.set_option(layers, "bitDepth", "32f")
            layers.getParam("processAllPlanes").set(True)
            layers.getParam("ocioOutputSpace").set(layers.getParam("ocioInputSpace").get())
            app.render(layers, 1, 1)
            natronheadless.check_rendered("%s/%s.0001.exr" % (out, name))
            back = app.createReader("%s/%s.0001.exr" % (out, name))
            back.getParam("ocioOutputSpace").set(back.getParam("ocioInputSpace").get())
            render_case(app, out, name + "_colour", back, gradient)
            depth_back = app.createNode("net.sf.openfx.ShufflePlugin")
            natronheadless.check(depth_back.connectInput(0, back), "the Shuffle cannot be connected")
            if depth_back.getParam("setGBAFromR") is not None:
                depth_back.getParam("setGBAFromR").set(False)
            natronheadless.set_option(depth_back, "outputR", "B.depth.Z")
            natronheadless.set_option(depth_back, "outputG", "B.depth.Z")
            natronheadless.set_option(depth_back, "outputB", "B.depth.Z")
            render_case(app, out, name + "_depth", depth_back, lambda x, y: (1. / DISTANCE,) * 3)
            for node in (depth_back, back, layers, between):
                node.destroy()

        # antialiasing: the share of the samples of a pixel that are in the card. The blue of the image is 0.5
        # everywhere: red and green are not looked at, a face of the card that covers only some samples of a
        # pixel is looked at where one of them is.
        shifted = create(app, "Card", [image], translate=(0.4 / WIDTH, 0., 0.))
        soft = create(app, "ScanlineRender", [None, shifted, camera])
        for level, share in (("none", 1.), ("low", 3 / 5.), ("medium", 6 / 9.), ("high", 9 / 13.)):
            natronheadless.set_option(soft, "antialiasing", level)
            name = "antialiasing_" + level
            write = make_write(app, soft, "%s/%s.####.pfm" % (out, name))
            app.render(write, 1, 1)
            natronheadless.check_rendered("%s/%s.0001.pfm" % (out, name))
            points = [(x, y) for y in range(HEIGHT) for x in range(WIDTH)]
            for (x, y), pixel in zip(points, natronheadless.read_pfm_pixels("%s/%s.0001.pfm" % (out, name), points)):
                want = 0.5 * (share if x == 0 else 1.)
                natronheadless.check(abs(pixel[2] - want) <= TOLERANCE,
                                     "%s: the blue of pixel (%d, %d) is %r, expected %r" % (name, x, y, pixel[2], want))
            write.destroy()
            print("%s: the first column is covered by %g, the others are whole" % (name, share))

        # the project saved and loaded renders the same
        project = out + "/geo3d.ntp"
        app.saveProjectAs(project)
        app.resetProject()
        loaded = app.loadProject(project)
        natronheadless.check(loaded is not None, "the project was not loaded")
        natronheadless.check(loaded.getNode("Render") is not None, "no node Render in the project loaded")
        natronheadless.check(abs(loaded.getNode("Small").getParam("uniform_scale").get() - 0.25) < 1e-9,
                             "the scale of the card was not loaded")
        render_case(loaded, out, "reloaded", loaded.getNode("Render"), with_small)
        loaded.resetProject()


natronheadless.run(geo3d_nodes)
