# A Teleport node is a pass-through whose input link is hidden in the node graph: it is drawn only when the Teleport
# or its source is selected, or when "Show inputs" is checked. The node shows the name of its source.
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

TELEPORT = "fr.inria.built-in.Teleport"
require_plugin(GENERATOR)


def edge_items():
    """The visible graphics items of the node graph that are links (class Edge is a QGraphicsLineItem)."""
    out = []
    for view in QtWidgets.QApplication.allWidgets():
        if view.metaObject().className().endswith("NodeGraph"):
            for it in view.scene().items():
                if isinstance(it, QtWidgets.QGraphicsLineItem) and it.isVisible():
                    out.append(it)
    return out


def node_texts():
    out = []
    for view in QtWidgets.QApplication.allWidgets():
        if view.metaObject().className().endswith("NodeGraph"):
            for it in view.scene().items():
                if isinstance(it, QtWidgets.QGraphicsTextItem) and it.isVisible():
                    out.append(it.toPlainText())
    return out


gen = app.createNode(GENERATOR)
gen.setLabel("plate")
wait_idle()
app.clearSelection()
wait_idle()
base = len(edge_items())

tp = app.createNode(TELEPORT)
check(tp is not None, "createNode(%s) failed" % TELEPORT)
for k in range(tp.getMaxInputCount()):
    tp.disconnectInput(k)
check(tp.connectInput(0, gen), "could not connect the Teleport")
app.clearSelection()
wait_idle()

# connected: the engine sees the source through the Teleport
check(tp.getInput(0) is not None and tp.getInput(0).getScriptName() == gen.getScriptName(), "the Teleport has no input")
check(any("plate" in t and t != "plate" for t in node_texts()), "the Teleport does not show the name of its source: %r" % node_texts())

hidden = len(edge_items())
app.selectNode(tp, True)
wait_idle()
shown_tp = len(edge_items())
check(shown_tp > hidden, "the link is not drawn when the Teleport is selected (%d, %d)" % (hidden, shown_tp))
app.clearSelection()
wait_idle()
check(len(edge_items()) == hidden, "the link is still drawn after the Teleport was deselected")
app.selectNode(gen, True)
wait_idle()
check(len(edge_items()) > hidden, "the link is not drawn when the source is selected")
app.clearSelection()
wait_idle()
check(len(edge_items()) == hidden, "the link is still drawn after the source was deselected")

tp.getParam("showInputs").setValue(True)
wait_idle()
check(len(edge_items()) > hidden, "the link is not drawn with Show inputs checked")
tp.getParam("showInputs").setValue(False)
wait_idle()
check(len(edge_items()) == hidden, "the link is still drawn with Show inputs unchecked")

# the source is renamed: the Teleport follows
gen.setLabel("bg_plate")
wait_idle()
check(any("bg_plate" in t and t != "bg_plate" for t in node_texts()), "the Teleport did not follow the new name: %r" % node_texts())
import os
if os.environ.get("TELEPORT_SHOT"):
    app.saveScreenshot(os.environ["TELEPORT_SHOT"], "nodeGraph")
print("teleport: link hidden (%d items), shown when selected (%d)" % (hidden, shown_tp))
