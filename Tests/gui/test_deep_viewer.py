"""The viewer shows a deep node: its samples flattened, without a DeepToImage.

    DeepRead deepA.####.exr (Tests/data/deep) -> Viewer, then DeepMerge(A, B) -> Viewer

At a zoom above 1 every pixel of the display window is displayed as deep_samples.py computes it from the samples
(sRGB, within 1 code), at frames 1 and 2, and for the merge of the two files. Zoomed out, where the viewer asks for
a smaller image than the deep data (which is rendered at full size, and scaled down by Natron), the image is still
there.
"""
import os
import sys

import NatronGuiTest
import natrontest
from natrontest import *

DATA = os.environ.get("NATRON_TEST_DEEP_DATA") or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(natrontest.__file__))), "data", "deep")
DATA = DATA.replace("\\", "/")
sys.path.insert(0, DATA)
import deep_samples as ds  # noqa: E402

TOLERANCE = 1  # 8-bit display codes
# The viewer writes the coordinates of the corners of the region of definition over the image, at its bottom left
# and top right corners: the pixels under these two labels are not compared.
LABELS = set((ds.DATA_X1 + i, ds.DATA_Y1) for i in range(5)) | set((ds.DATA_X2 - 1 - i, ds.DATA_Y2 - 1) for i in range(5))

viewer_node_ = viewer_node(app)
viewer = app.getViewer("Viewer1")


def deep_read(pattern, first, last):
    node = app.createNode("fr.inria.built-in.DeepRead")
    check(node is not None, "no DeepRead node")
    node.getParam("filename").set(DATA + "/" + pattern)
    node.getParam("firstFrame").set(first)
    node.getParam("lastFrame").set(last)
    return node


def displayed(node, frame, zoom):
    """The colours displayed at the centre of every pixel of the display window."""
    viewer_node_.disconnectInput(0)
    viewer_node_.connectInput(0, node)
    viewer.seek(frame)
    viewer.setZoom(zoom)
    viewer.setCenter(ds.WIDTH / 2.0, ds.HEIGHT / 2.0)
    viewer.renderCurrentFrame(True)
    wait_idle()
    return dict(((x, y), NatronGuiTest.getDisplayedPixel("Viewer1", x + 0.5, y + 0.5))
                for y in range(ds.HEIGHT) for x in range(ds.WIDTH))


def check_displayed(what, node, frame, expected):
    shown = displayed(node, frame, 8.0)
    failures = []
    lit = 0
    for (x, y), colour in sorted(shown.items()):
        if (x, y) in LABELS:
            continue
        want = [srgb8(v) for v in expected(x, y)[:3]]
        lit += 1 if max(want) > 0 else 0
        if any(abs(colour[c] - want[c]) > TOLERANCE for c in range(3)):
            failures.append("(%d, %d): displayed %r, expected %r" % (x, y, tuple(colour[:3]), tuple(want)))
    check(lit > 20, "%s: the expected image is black" % what)
    check(not failures, "%s: %d pixels differ:\n  %s" % (what, len(failures), "\n  ".join(failures[:12])))
    print("%s: %d pixels displayed as expected (%d not black)" % (what, len(shown), lit))


a = deep_read("deepA.####.exr", 1, 2)
b = deep_read("deepB.0001.exr", 1, 1)
merge = app.createNode("fr.inria.built-in.DeepMerge")
merge.connectInput(0, a)
merge.connectInput(1, b)

check_displayed("DeepRead at frame 1", a, 1, lambda x, y: ds.flatten(ds.samples_a(x, y, 1)))
check_displayed("DeepRead at frame 2", a, 2, lambda x, y: ds.flatten(ds.samples_a(x, y, 2)))
check_displayed("DeepMerge", merge, 1, lambda x, y: ds.flatten(ds.samples_a(x, y, 1) + ds.samples_b(x, y)))

# zoomed out: the viewer asks for the image at half and quarter size
for zoom in (0.4, 0.2):
    shown = displayed(merge, 1, zoom)
    lit = sum(1 for colour in shown.values() if max(colour[:3]) > 0)
    check(lit > 20, "at zoom %g only %d of the %d points sampled are not black" % (zoom, lit, len(shown)))
    print("zoom %g: %d points not black" % (zoom, lit))

