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
# "Jump to source" selects the source
app.clearSelection()
wait_idle()
tp.getParam("jumpToSource").trigger()
wait_idle()
sel = app.getSelectedNodes()
check(len(sel) == 1 and same_node(sel[0], gen), "Jump to source selected %r" % [n.getScriptName() for n in sel])
app.clearSelection()
wait_idle()

import os

import NatronGuiTest


def teleports(a):
    return [n for n in a.getChildren() if n.getPluginID() == TELEPORT]


def source_name(n):
    return n.getInput(0).getScriptName() if n.getInput(0) is not None else None


def check_link_hidden(node, what):
    """The link of node is drawn when it is selected only."""
    app.clearSelection()
    wait_idle()
    n0 = len(edge_items())
    app.selectNode(node, True)
    wait_idle()
    check(len(edge_items()) > n0, "%s: the link is not drawn when the Teleport is selected" % what)
    app.clearSelection()
    wait_idle()
    check(len(edge_items()) == n0, "%s: the link is still drawn after the Teleport was deselected" % what)


def clipboard_works():
    """Copy and paste of nodes go through the system clipboard, which is not available in a locked session."""
    cb = QtWidgets.QApplication.clipboard()
    cb.setText("natron_test_teleport")
    return cb.text() == "natron_test_teleport"


paste_checked = clipboard_works()
if paste_checked:
    # a Teleport copied alone keeps its source when it is pasted
    app.selectNode(tp, True)
    wait_idle()
    app.copySelectedNodes()
    app.clearSelection()
    app.pasteNodes()
    wait_idle()
    pasted = [n for n in teleports(app) if not same_node(n, tp)]
    check(len(pasted) == 1, "paste of a Teleport: %d new Teleport nodes" % len(pasted))
    check(source_name(pasted[0]) == gen.getScriptName(), "the Teleport pasted alone has the source %r" % source_name(pasted[0]))
    check_link_hidden(pasted[0], "pasted alone")

    # copied with its source, the pasted Teleport reads the pasted source
    app.selectNode(gen, True)
    app.selectNode(tp, False)
    wait_idle()
    app.copySelectedNodes()
    app.clearSelection()
    app.pasteNodes()
    wait_idle()
    known = [tp] + pasted
    pasted2 = [n for n in teleports(app) if not any(same_node(n, k) for k in known)]
    check(len(pasted2) == 1, "paste of a source and its Teleport: %d new Teleport nodes" % len(pasted2))
    src2 = source_name(pasted2[0])
    check(src2 is not None and src2 != gen.getScriptName(), "the Teleport pasted with its source has the source %r" % src2)
    check_link_hidden(pasted2[0], "pasted with its source")
    # the copy of the source gets another name: further down, a part of "bg_plate" must be the name of one node
    app.getNode(src2).setLabel("copy_of_source")
    wait_idle()
else:
    print("teleport: the system clipboard is not available, copy and paste NOT checked")

# the entries of the node graph menu: "Teleport of Selected Node" and "Teleport of Node..." (its slot, by name)
def graph_view():
    for view in QtWidgets.QApplication.allWidgets():
        if view.metaObject().className().endswith("NodeGraph") and view.isVisible():
            return view
    return None


def new_teleports(known):
    return [n for n in teleports(app) if not any(same_node(n, k) for k in known)]


view = graph_view()
check(view is not None, "no node graph")
known = teleports(app)
app.clearSelection()
app.selectNode(gen, True)
wait_idle()
check(QtCore.QMetaObject.invokeMethod(view, "createTeleportsOfSelection"), "createTeleportsOfSelection: no such slot")
wait_idle()
made = new_teleports(known)
check(len(made) == 1, "Teleport of Selected Node: %d new Teleport nodes" % len(made))
check(source_name(made[0]) == gen.getScriptName(), "Teleport of Selected Node has the source %r" % source_name(made[0]))
sel = app.getSelectedNodes()
check(len(sel) == 1 and same_node(sel[0], made[0]), "the new Teleport is not the selection: %r" % [n.getScriptName() for n in sel])
check_link_hidden(made[0], "made from the selection")
# of a Teleport: it reads the source of that Teleport, not the Teleport
known = teleports(app)
app.clearSelection()
app.selectNode(tp, True)
wait_idle()
QtCore.QMetaObject.invokeMethod(view, "createTeleportsOfSelection")
wait_idle()
made2 = new_teleports(known)
check(len(made2) == 1 and source_name(made2[0]) == gen.getScriptName(),
      "Teleport of a Teleport: %r" % [source_name(n) for n in made2])
# by the name of the node, typed in the dialog
def teleport_dialog(text, accept):
    seen = []

    def handler(title, dialog_text, class_name):
        dialog = QtWidgets.QApplication.activeModalWidget()
        check(dialog is not None, "no modal dialog (%s)" % class_name)
        fields = dialog.findChildren(QtWidgets.QLineEdit)
        seen.append(len(fields))
        if fields:
            fields[0].setText(text)
        if accept:
            dialog.accept()
        else:
            dialog.reject()
        return None
    NatronGuiTest.setDialogAnswers([handler])
    QtCore.QMetaObject.invokeMethod(view, "popTeleportDialog")
    wait_idle()
    check(seen == [1], "the Teleport of Node dialog was not shown with its name field: %r" % seen)


made3 = []
for typed in ("bg_plate", "G_PLA"):     # the whole name, then a part of it that one node only has
    known = teleports(app)
    app.clearSelection()
    wait_idle()
    teleport_dialog(typed, True)
    new = new_teleports(known)
    check(len(new) == 1 and source_name(new[0]) == gen.getScriptName(),
          "Teleport of the node named %s: %r" % (typed, [source_name(n) for n in new]))
    made3 += new
known = teleports(app)
teleport_dialog("bg_plate", False)
check(not new_teleports(known), "a Teleport was made though the dialog was cancelled")
for n in made + made2 + made3:
    n.destroy()
wait_idle()

if os.environ.get("TELEPORT_SHOT"):
    app.saveScreenshot(os.environ["TELEPORT_SHOT"], "nodeGraph")
# saved and loaded again: same sources, links hidden, names shown
before = sorted((n.getScriptName(), source_name(n)) for n in teleports(app))
path = os.path.join(os.environ.get("TEMP", os.environ.get("TMPDIR", "/tmp")), "natron_test_teleport_%d.ntp" % os.getpid())
check(app.saveProjectAs(path), "saveProjectAs() failed")
loaded = app.loadProject(path) or app
wait_idle()
after = sorted((n.getScriptName(), source_name(n)) for n in teleports(loaded))
check(after == before, "after save and load the Teleport nodes are %r, expected %r" % (after, before))
check(sum(1 for t in node_texts() if any(s in t and not t.startswith(s) for s in ("bg_plate", "copy_of_source"))) == len(before),
      "after load the Teleport nodes do not show their sources: %r" % [t.encode("ascii", "replace") for t in node_texts()])
n0 = len(edge_items())
teleports(loaded)[0].getParam("showInputs").setValue(True)
wait_idle()
check(len(edge_items()) > n0, "after load the link of a Teleport was drawn though Show inputs was unchecked")
for f in (path, path + ".lock"):
    if os.path.exists(f):
        os.remove(f)
print("teleport: link hidden (%d items), shown when selected (%d)" % (hidden, shown_tp))
