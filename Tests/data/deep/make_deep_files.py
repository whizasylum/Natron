# -*- coding: utf-8 -*-
"""Writes the deep OpenEXR files of this directory (see deep_samples.py). Needs the Python module of OpenImageIO.

    python make_deep_files.py

The files are in the repository: run it again only to change them.
"""
import os

import OpenImageIO as oiio

import deep_samples as ds

HERE = os.path.dirname(os.path.abspath(__file__))
NAMES = ("R", "G", "B", "A", "Z", "ZBack")


def write_deep(name, samples, frame, tiled):
    width, height = ds.DATA_X2 - ds.DATA_X1, ds.DATA_Y2 - ds.DATA_Y1
    spec = oiio.ImageSpec(width, height, len(NAMES), oiio.FLOAT)
    spec.channelnames = NAMES
    # in a file the rows are counted from the top of the display window
    spec.x, spec.y = ds.DATA_X1, ds.HEIGHT - ds.DATA_Y2
    spec.full_x, spec.full_y, spec.full_width, spec.full_height = 0, 0, ds.WIDTH, ds.HEIGHT
    spec.deep = True
    spec.attribute("compression", "zips")
    if tiled:
        spec.tile_width, spec.tile_height = 8, 4
    data = oiio.DeepData()
    data.init(spec)
    for j in range(height):
        for i in range(width):
            pixel = j * width + i
            pixel_samples = samples(ds.DATA_X1 + i, ds.HEIGHT - 1 - (spec.y + j), frame)
            data.set_samples(pixel, len(pixel_samples))
            for k, (front, back, rgba) in enumerate(pixel_samples):
                for c in range(4):
                    data.set_deep_value(pixel, c, k, rgba[c])
                data.set_deep_value(pixel, 4, k, front)
                data.set_deep_value(pixel, 5, k, back)
    path = os.path.join(HERE, name)
    out = oiio.ImageOutput.create(path)
    assert out, oiio.geterror()
    assert out.open(path, spec), out.geterror()
    assert out.write_deep_image(data), out.geterror()
    out.close()
    print("written:", path)


if __name__ == "__main__":
    write_deep("deepA.0001.exr", ds.samples_a, 1, False)
    write_deep("deepA.0002.exr", ds.samples_a, 2, False)
    write_deep("deepB.0001.exr", ds.samples_b, 1, True)
