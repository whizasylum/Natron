/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

#ifndef NATRON_GUI_SHUFFLEPANEL_H
#define NATRON_GUI_SHUFFLEPANEL_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <memory>

#include "Global/Macros.h"
CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QWidget>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Global/GlobalDefines.h"
#include "Gui/GuiFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief A picture of what a Shuffle node does: the channels of an input layer on the left, the channels of
 * the output layer on the right, and one wire per output channel. A wire is drawn by dragging from one side
 * to the other; the 0 and 1 buttons of an output channel give it a constant.
 * The panel has no state of its own: it shows and sets the R, G, B and A choice parameters of the node.
 **/
struct ShufflePanelPrivate;
class ShufflePanel
    : public QWidget
{
    Q_OBJECT

public:

    ShufflePanel(const NodeGuiPtr& node,
                 DockablePanel* panel);

    virtual ~ShufflePanel();

    /// True if the node is one that this panel can show
    static bool isShuffleNode(const NodePtr& node);

    virtual QSize sizeHint() const OVERRIDE FINAL;
    virtual QSize minimumSizeHint() const OVERRIDE FINAL;

public Q_SLOTS:

    /// The parameters changed (value or menu): read them again
    void refresh();

    void onShownLayerChanged(int index);

private:

    virtual void paintEvent(QPaintEvent* e) OVERRIDE FINAL;
    virtual void mousePressEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseMoveEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseReleaseEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void leaveEvent(QEvent* e) OVERRIDE FINAL;
    virtual void resizeEvent(QResizeEvent* e) OVERRIDE FINAL;

    std::unique_ptr<ShufflePanelPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_GUI_SHUFFLEPANEL_H
