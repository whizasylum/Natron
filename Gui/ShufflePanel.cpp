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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "ShufflePanel.h"

#include <algorithm>
#include <string>
#include <vector>

#include <QComboBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/ViewIdx.h"

#include "Gui/DockablePanel.h"
#include "Gui/KnobGui.h"
#include "Gui/KnobUndoCommand.h"
#include "Gui/NodeGui.h"

#define kShufflePluginID "net.sf.openfx.ShufflePlugin"
#define kShuffleOutputLayerParam "outputLayer"
#define kShuffleSetGBAFromRParam "setGBAFromR"
#define kShuffleOption0 "0"
#define kShuffleOption1 "1"

NATRON_NAMESPACE_ENTER

namespace {
const char* const outputParams[4] = { "outputR", "outputG", "outputB", "outputA" };
const int kMargin = 6;
const int kSocketRadius = 5;
const int kHitRadius = 10;

struct SourceRow
{
    bool header; // the title of a layer that is not the one of the menu
    std::string id; // the option of the choice parameters (empty for a header)
    QString text;
    QColor color;
    QRectF rect;
    QPointF socket;
};

struct OutputRow
{
    KnobChoiceWPtr knob;
    QString text;
    QColor color;
    std::string value; // id of the selected option
    bool enabled;
    QRectF rect;
    QRectF zero, one;
    QPointF socket;
};

enum DragEnum
{
    eDragNone = 0,
    eDragFromSource,
    eDragFromOutput
};

// "A.Color.R" -> "A.Color" and "R"; a text without a dot has no layer
void
splitChannel(const QString& label,
             QString* layer,
             QString* channel)
{
    int dot = label.lastIndexOf( QLatin1Char('.') );

    if (dot < 0) {
        layer->clear();
        *channel = label;
    } else {
        *layer = label.left(dot);
        *channel = label.mid(dot + 1);
    }
}

QColor
channelColor(const QString& channel)
{
    const QString c = channel.toLower();

    if ( ( c == QLatin1String("r") ) || ( c == QLatin1String("red") ) ) {
        return QColor(214, 58, 58);
    } else if ( ( c == QLatin1String("g") ) || ( c == QLatin1String("green") ) ) {
        return QColor(62, 196, 72);
    } else if ( ( c == QLatin1String("b") ) || ( c == QLatin1String("blue") ) ) {
        return QColor(66, 112, 224);
    } else if ( ( c == QLatin1String("a") ) || ( c == QLatin1String("alpha") ) ) {
        return QColor(214, 214, 214);
    }

    return QColor(150, 150, 150);
}

QString
optionText(const ChoiceOption& o)
{
    return QString::fromUtf8( o.label.empty() ? o.id.c_str() : o.label.c_str() );
}
} // anon namespace

struct ShufflePanelPrivate
{
    DockablePanel* panel;
    KnobChoiceWPtr outputLayer;
    QComboBox* layerCombo;
    QStringList layers; // the layers of the menus, in their order
    QString shownLayer;
    bool shownLayerChosen; // the user picked a layer in the menu
    std::vector<SourceRow> sources;
    OutputRow outputs[4];
    QString outputTitle;
    QRectF leftBlock, rightBlock, outputTitleRect;
    DragEnum drag;
    int dragIndex;
    QPointF dragPos;
    int hoverSource, hoverOutput;
    int neededHeight;

    ShufflePanelPrivate(DockablePanel* p)
        : panel(p)
        , outputLayer()
        , layerCombo(0)
        , layers()
        , shownLayer()
        , shownLayerChosen(false)
        , sources()
        , outputTitle()
        , leftBlock()
        , rightBlock()
        , outputTitleRect()
        , drag(eDragNone)
        , dragIndex(-1)
        , dragPos()
        , hoverSource(-1)
        , hoverOutput(-1)
        , neededHeight(120)
    {
        for (int i = 0; i < 4; ++i) {
            outputs[i].enabled = true;
        }
    }

    int rowHeight(const QWidget* w) const
    {
        return w->fontMetrics().height() + 8;
    }

    void layout(QWidget* w);

    int sourceAt(const QPointF& p) const;

    int outputAt(const QPointF& p) const;

    void setOutput(int output, const std::string& id);
};

ShufflePanel::ShufflePanel(const NodeGuiPtr& node,
                           DockablePanel* panel)
    : QWidget(panel)
    , _imp( new ShufflePanelPrivate(panel) )
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setToolTip( tr("Drag from a channel of the input to a channel of the output (or the other way) to connect them. "
                   "The 0 and 1 buttons give a constant to an output channel.") );

    _imp->layerCombo = new QComboBox(this);
    _imp->layerCombo->setToolTip( tr("The input layer shown on the left. The layers that the node reads are always shown.") );
    QObject::connect( _imp->layerCombo, SIGNAL(activated(int)), this, SLOT(onShownLayerChanged(int)) );

    NodePtr internalNode = node->getNode();
    for (int i = 0; i < 4; ++i) {
        KnobChoicePtr k = std::dynamic_pointer_cast<KnobChoice>( internalNode->getKnobByName(outputParams[i]) );
        _imp->outputs[i].knob = k;
        if (!k) {
            continue;
        }
        QObject::connect( k.get(), SIGNAL(populated()), this, SLOT(refresh()) );
        QObject::connect( k.get(), SIGNAL(entriesReset()), this, SLOT(refresh()) );
        QObject::connect( k.get(), SIGNAL(entryAppended()), this, SLOT(refresh()) );
        std::shared_ptr<KnobSignalSlotHandler> handler = k->getSignalSlotHandler();
        if (handler) {
            QObject::connect( handler.get(), SIGNAL(valueChanged(ViewSpec,int,int)), this, SLOT(refresh()) );
            QObject::connect( handler.get(), SIGNAL(enabledChanged()), this, SLOT(refresh()) );
            QObject::connect( handler.get(), SIGNAL(secretChanged()), this, SLOT(refresh()) );
        }
    }
    KnobChoicePtr layer = std::dynamic_pointer_cast<KnobChoice>( internalNode->getKnobByName(kShuffleOutputLayerParam) );
    _imp->outputLayer = layer;
    if (layer) {
        QObject::connect( layer.get(), SIGNAL(populated()), this, SLOT(refresh()) );
        std::shared_ptr<KnobSignalSlotHandler> handler = layer->getSignalSlotHandler();
        if (handler) {
            QObject::connect( handler.get(), SIGNAL(valueChanged(ViewSpec,int,int)), this, SLOT(refresh()) );
        }
    }
    // The panel replaces the four menus, and connects one channel at a time
    if (panel) {
        for (int i = 0; i < 4; ++i) {
            KnobGuiPtr knobGui = panel->getKnobGui( _imp->outputs[i].knob.lock() );
            if (knobGui) {
                knobGui->setHiddenByPanel(true);
            }
        }
        KnobGuiPtr knobGui = panel->getKnobGui( internalNode->getKnobByName(kShuffleSetGBAFromRParam) );
        if (knobGui) {
            knobGui->setHiddenByPanel(true);
        }
    }
    refresh();
}

ShufflePanel::~ShufflePanel()
{
}

bool
ShufflePanel::isShuffleNode(const NodePtr& node)
{
    if ( !node || (node->getPluginID() != kShufflePluginID) ) {
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        if ( !std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(outputParams[i]) ) ) {
            return false;
        }
    }

    return true;
}

QSize
ShufflePanel::sizeHint() const
{
    return QSize(420, _imp->neededHeight);
}

QSize
ShufflePanel::minimumSizeHint() const
{
    return QSize(300, _imp->neededHeight);
}

void
ShufflePanel::onShownLayerChanged(int index)
{
    if ( (index < 0) || ( index >= _imp->layers.size() ) ) {
        return;
    }
    _imp->shownLayer = _imp->layers[index];
    _imp->shownLayerChosen = true;
    refresh();
}

void
ShufflePanel::refresh()
{
    // The menu of the first parameter that exists gives the channels: the four menus are the same.
    std::vector<ChoiceOption> options;
    for (int i = 0; i < 4; ++i) {
        KnobChoicePtr k = _imp->outputs[i].knob.lock();
        if (k) {
            options = k->getEntries_mt_safe();
            break;
        }
    }

    _imp->layers.clear();
    for (std::size_t i = 0; i < options.size(); ++i) {
        QString layer, channel;
        splitChannel(optionText(options[i]), &layer, &channel);
        if ( !layer.isEmpty() && !_imp->layers.contains(layer) ) {
            _imp->layers.push_back(layer);
        }
    }

    // The output channels, and the layers that they read
    QString outputLayerName;
    {
        KnobChoicePtr layer = _imp->outputLayer.lock();
        if (layer) {
            outputLayerName = optionText( layer->getActiveEntry() );
        }
    }
    _imp->outputTitle = outputLayerName.isEmpty() ? tr("Output") : outputLayerName;
    QStringList usedLayers;
    for (int i = 0; i < 4; ++i) {
        OutputRow& row = _imp->outputs[i];
        KnobChoicePtr k = row.knob.lock();
        row.value.clear();
        row.enabled = false;
        row.text.clear();
        if (!k) {
            continue;
        }
        const QString name = QString::fromUtf8( k->getLabel().c_str() );
        row.text = name;
        row.color = channelColor(name);
        row.enabled = k->isEnabled(0) && !k->getIsSecret();
        ChoiceOption active = k->getActiveEntry();
        row.value = active.id;
        QString layer, channel;
        splitChannel(optionText(active), &layer, &channel);
        if ( row.enabled && !layer.isEmpty() && _imp->layers.contains(layer) && !usedLayers.contains(layer) ) {
            usedLayers.push_back(layer);
        }
    }

    if ( !_imp->shownLayerChosen || !_imp->layers.contains(_imp->shownLayer) ) {
        _imp->shownLayerChosen = _imp->shownLayerChosen && _imp->layers.contains(_imp->shownLayer);
        if ( !usedLayers.isEmpty() ) {
            _imp->shownLayer = usedLayers.front();
        } else if ( !_imp->layers.isEmpty() ) {
            _imp->shownLayer = _imp->layers.front();
        } else {
            _imp->shownLayer.clear();
        }
    }

    _imp->layerCombo->blockSignals(true);
    _imp->layerCombo->clear();
    _imp->layerCombo->addItems(_imp->layers);
    _imp->layerCombo->setCurrentIndex( _imp->layers.indexOf(_imp->shownLayer) );
    _imp->layerCombo->blockSignals(false);

    // The rows of the left side: the layer of the menu, then the other layers that the node reads
    QStringList shown;
    if ( !_imp->shownLayer.isEmpty() ) {
        shown.push_back(_imp->shownLayer);
    }
    Q_FOREACH(const QString &layer, _imp->layers) {
        if ( usedLayers.contains(layer) && !shown.contains(layer) ) {
            shown.push_back(layer);
        }
    }
    _imp->sources.clear();
    for (int l = 0; l < shown.size(); ++l) {
        if (l > 0) {
            SourceRow header;
            header.header = true;
            header.text = shown[l];
            _imp->sources.push_back(header);
        }
        for (std::size_t i = 0; i < options.size(); ++i) {
            QString layer, channel;
            splitChannel(optionText(options[i]), &layer, &channel);
            if (layer != shown[l]) {
                continue;
            }
            SourceRow row;
            row.header = false;
            row.id = options[i].id;
            row.text = channel;
            row.color = channelColor(channel);
            _imp->sources.push_back(row);
        }
    }

    _imp->layout(this);
    updateGeometry();
    update();
} // ShufflePanel::refresh

void
ShufflePanelPrivate::layout(QWidget* w)
{
    const int rowH = rowHeight(w);
    const int titleH = std::max( rowH, layerCombo->sizeHint().height() );
    const double width = std::max(w->width(), 300);
    const double blockW = std::max(110., (width - 2 * kMargin) * 0.4);

    // left: the menu, then one row per channel
    double y = kMargin;
    const double leftX = kMargin;
    layerCombo->setGeometry(int(leftX), int(y), int(blockW), titleH);
    y += titleH + 4;
    const double rowsTop = y;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        sources[i].rect = QRectF(leftX, y, blockW, rowH);
        sources[i].socket = QPointF(leftX + blockW - kSocketRadius - 6, y + rowH / 2.);
        y += rowH;
    }
    leftBlock = QRectF(leftX, rowsTop - 2, blockW, std::max(double(rowH), y - rowsTop) + 4);
    const double leftBottom = y;

    // right: the name of the output layer, then one row per output channel
    const double rightX = width - kMargin - blockW;
    outputTitleRect = QRectF(rightX, kMargin, blockW, titleH);
    y = rowsTop;
    for (int i = 0; i < 4; ++i) {
        OutputRow& row = outputs[i];
        row.rect = QRectF(rightX, y, blockW, rowH);
        row.socket = QPointF(rightX + kSocketRadius + 6, y + rowH / 2.);
        const double b = rowH - 6;
        row.zero = QRectF(row.socket.x() + kSocketRadius + 6, y + 3, b, b);
        row.one = QRectF(row.zero.right() + 3, y + 3, b, b);
        y += rowH;
    }
    rightBlock = QRectF(rightX, rowsTop - 2, blockW, y - rowsTop + 4);

    neededHeight = int(std::max(leftBottom, y)) + kMargin + 2;
    w->setFixedHeight(neededHeight);
}

int
ShufflePanelPrivate::sourceAt(const QPointF& p) const
{
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if ( !sources[i].header && sources[i].rect.contains(p) ) {
            return int(i);
        }
    }
    // a little outside of the block, next to a socket
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if ( !sources[i].header && (QLineF(sources[i].socket, p).length() <= kHitRadius) ) {
            return int(i);
        }
    }

    return -1;
}

int
ShufflePanelPrivate::outputAt(const QPointF& p) const
{
    for (int i = 0; i < 4; ++i) {
        if ( outputs[i].enabled && ( outputs[i].rect.contains(p) || (QLineF(outputs[i].socket, p).length() <= kHitRadius) ) ) {
            return i;
        }
    }

    return -1;
}

void
ShufflePanelPrivate::setOutput(int output,
                               const std::string& id)
{
    KnobChoicePtr k = outputs[output].knob.lock();

    if (!k) {
        return;
    }
    const std::vector<ChoiceOption> options = k->getEntries_mt_safe();
    int index = -1;
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (options[i].id == id) {
            index = int(i);
            break;
        }
    }
    const int oldIndex = k->getValue(0);
    if ( (index < 0) || ( (index == oldIndex) && (outputs[output].value == id) ) ) {
        return;
    }
    // The plug-in may follow a user edit of R by setting G, B and A from the same layer. A wire is
    // one connection: put the other channels back.
    int others[4];
    for (int i = 0; i < 4; ++i) {
        KnobChoicePtr o = outputs[i].knob.lock();
        others[i] = o ? o->getValue(0) : -1;
    }
    KnobGuiPtr knobGui = panel ? panel->getKnobGui(k) : KnobGuiPtr();
    if (knobGui) {
        // the same path as the menu of the parameter, for undo
        knobGui->pushUndoCommand( new KnobUndoCommand<int>(knobGui, oldIndex, index, 0, true) );
    } else {
        k->setValue(index, ViewSpec::all(), 0);
    }
    for (int i = 0; i < 4; ++i) {
        KnobChoicePtr o = outputs[i].knob.lock();
        if ( o && (i != output) && (others[i] >= 0) && (o->getValue(0) != others[i]) ) {
            o->setValue(others[i], ViewSpec::all(), 0);
        }
    }
}

void
ShufflePanel::resizeEvent(QResizeEvent* e)
{
    _imp->layout(this);
    QWidget::resizeEvent(e);
}

void
ShufflePanel::paintEvent(QPaintEvent* /*e*/)
{
    QPainter p(this);

    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor text = palette().color(QPalette::WindowText);
    const QColor dimText = palette().color(QPalette::Disabled, QPalette::WindowText);
    const QColor back = palette().color(QPalette::Window).darker(118);
    const QColor border = palette().color(QPalette::Window).lighter(160);

    p.setPen( QPen(border, 1) );
    p.setBrush(back);
    p.drawRoundedRect(_imp->leftBlock, 3, 3);
    p.drawRoundedRect(_imp->rightBlock, 3, 3);

    // the title of the output side, drawn like a header
    p.setPen(text);
    p.drawText( _imp->outputTitleRect, Qt::AlignCenter, fontMetrics().elidedText( _imp->outputTitle, Qt::ElideMiddle, int( _imp->outputTitleRect.width() ) ) );

    // left rows
    for (std::size_t i = 0; i < _imp->sources.size(); ++i) {
        const SourceRow& row = _imp->sources[i];
        if (row.header) {
            p.setPen(border);
            p.drawLine( QPointF(row.rect.left() + 4, row.rect.top() + 1), QPointF(row.rect.right() - 4, row.rect.top() + 1) );
            p.setPen(dimText);
            p.drawText(row.rect.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft,
                       fontMetrics().elidedText( row.text, Qt::ElideMiddle, int(row.rect.width() - 12) ) );
            continue;
        }
        p.setPen(text);
        const QRectF textRect( row.rect.left() + 6, row.rect.top(), row.socket.x() - kSocketRadius - 6 - row.rect.left() - 6, row.rect.height() );
        p.drawText( textRect, Qt::AlignVCenter | Qt::AlignRight, fontMetrics().elidedText( row.text, Qt::ElideLeft, int( textRect.width() ) ) );
    }

    // right rows: the 0 and 1 buttons and the names
    for (int i = 0; i < 4; ++i) {
        const OutputRow& row = _imp->outputs[i];
        if ( row.text.isEmpty() ) {
            continue;
        }
        const bool isZero = row.value == kShuffleOption0;
        const bool isOne = row.value == kShuffleOption1;
        for (int b = 0; b < 2; ++b) {
            const QRectF& r = b == 0 ? row.zero : row.one;
            const bool on = row.enabled && (b == 0 ? isZero : isOne);
            p.setPen( QPen(on ? text : border, 1) );
            p.setBrush( on ? ( b == 0 ? QColor(0, 0, 0) : QColor(235, 235, 235) ) : back.lighter(125) );
            p.drawRoundedRect(r, 2, 2);
            p.setPen( on ? ( b == 0 ? QColor(235, 235, 235) : QColor(0, 0, 0) ) : (row.enabled ? text : dimText) );
            p.drawText( r, Qt::AlignCenter, b == 0 ? QString::fromUtf8("0") : QString::fromUtf8("1") );
        }
        p.setPen(row.enabled ? text : dimText);
        const QRectF textRect( row.one.right() + 8, row.rect.top(), row.rect.right() - 6 - row.one.right() - 8, row.rect.height() );
        p.drawText( textRect, Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText( row.text, Qt::ElideRight, int( textRect.width() ) ) );
    }

    // wires
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < 4; ++i) {
        const OutputRow& row = _imp->outputs[i];
        if ( !row.enabled || row.value.empty() ) {
            continue;
        }
        if ( (_imp->drag == eDragFromOutput) && (_imp->dragIndex == i) ) {
            continue; // this wire is in the user's hand
        }
        for (std::size_t s = 0; s < _imp->sources.size(); ++s) {
            const SourceRow& src = _imp->sources[s];
            if ( src.header || (src.id != row.value) ) {
                continue;
            }
            QPainterPath path(src.socket);
            const double dx = (row.socket.x() - src.socket.x()) * 0.5;
            path.cubicTo(src.socket + QPointF(dx, 0), row.socket - QPointF(dx, 0), row.socket);
            p.setPen( QPen(src.color, 2) );
            p.drawPath(path);
            break;
        }
    }
    if (_imp->drag != eDragNone) {
        QPointF from;
        QColor c;
        if ( (_imp->drag == eDragFromSource) && ( _imp->dragIndex < (int)_imp->sources.size() ) ) {
            from = _imp->sources[_imp->dragIndex].socket;
            c = _imp->sources[_imp->dragIndex].color;
        } else {
            from = _imp->outputs[_imp->dragIndex].socket;
            c = ( (_imp->hoverSource >= 0) && ( _imp->hoverSource < (int)_imp->sources.size() ) ) ? _imp->sources[_imp->hoverSource].color : QColor(150, 150, 150);
        }
        QPainterPath path(from);
        const double dx = (_imp->dragPos.x() - from.x()) * 0.5;
        path.cubicTo(from + QPointF(dx, 0), _imp->dragPos - QPointF(dx, 0), _imp->dragPos);
        p.setPen( QPen(c, 2, Qt::DashLine) );
        p.drawPath(path);
    }

    // sockets, over the wires
    for (std::size_t i = 0; i < _imp->sources.size(); ++i) {
        const SourceRow& row = _imp->sources[i];
        if (row.header) {
            continue;
        }
        const bool hover = (int)i == _imp->hoverSource;
        p.setPen( QPen(hover ? text : back.darker(150), hover ? 2 : 1) );
        p.setBrush(row.color);
        p.drawEllipse(row.socket, kSocketRadius, kSocketRadius);
    }
    for (int i = 0; i < 4; ++i) {
        const OutputRow& row = _imp->outputs[i];
        if ( row.text.isEmpty() ) {
            continue;
        }
        const bool hover = i == _imp->hoverOutput;
        p.setPen( QPen(hover ? text : back.darker(150), hover ? 2 : 1) );
        p.setBrush( row.enabled ? row.color : row.color.darker(250) );
        p.drawEllipse(row.socket, kSocketRadius, kSocketRadius);
    }
} // ShufflePanel::paintEvent

void
ShufflePanel::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);

        return;
    }
    const QPointF pos = e->pos();
    for (int i = 0; i < 4; ++i) {
        const OutputRow& row = _imp->outputs[i];
        if (!row.enabled) {
            continue;
        }
        if ( row.zero.contains(pos) ) {
            _imp->setOutput(i, kShuffleOption0);

            return;
        }
        if ( row.one.contains(pos) ) {
            _imp->setOutput(i, kShuffleOption1);

            return;
        }
    }
    int s = _imp->sourceAt(pos);
    int o = s >= 0 ? -1 : _imp->outputAt(pos);
    if (s >= 0) {
        _imp->drag = eDragFromSource;
        _imp->dragIndex = s;
    } else if (o >= 0) {
        _imp->drag = eDragFromOutput;
        _imp->dragIndex = o;
    } else {
        return;
    }
    _imp->dragPos = pos;
    update();
}

void
ShufflePanel::mouseMoveEvent(QMouseEvent* e)
{
    const QPointF pos = e->pos();
    const int s = (_imp->drag == eDragFromSource) ? -1 : _imp->sourceAt(pos);
    const int o = (_imp->drag == eDragFromOutput) ? -1 : _imp->outputAt(pos);

    if ( (s != _imp->hoverSource) || (o != _imp->hoverOutput) || (_imp->drag != eDragNone) ) {
        _imp->hoverSource = s;
        _imp->hoverOutput = o;
        _imp->dragPos = pos;
        update();
    }
}

void
ShufflePanel::mouseReleaseEvent(QMouseEvent* e)
{
    if ( (e->button() != Qt::LeftButton) || (_imp->drag == eDragNone) ) {
        QWidget::mouseReleaseEvent(e);

        return;
    }
    const QPointF pos = e->pos();
    const DragEnum drag = _imp->drag;
    const int index = _imp->dragIndex;
    _imp->drag = eDragNone;
    _imp->dragIndex = -1;
    if (drag == eDragFromSource) {
        const int o = _imp->outputAt(pos);
        if ( (o >= 0) && ( index < (int)_imp->sources.size() ) ) {
            const std::string id = _imp->sources[index].id; // refresh() rebuilds the rows
            _imp->setOutput(o, id);
        }
    } else {
        const int s = _imp->sourceAt(pos);
        if (s >= 0) {
            const std::string id = _imp->sources[s].id;
            _imp->setOutput(index, id);
        }
    }
    update();
}

void
ShufflePanel::leaveEvent(QEvent* e)
{
    if ( (_imp->hoverSource != -1) || (_imp->hoverOutput != -1) ) {
        _imp->hoverSource = -1;
        _imp->hoverOutput = -1;
        update();
    }
    QWidget::leaveEvent(e);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING

#include "moc_ShufflePanel.cpp"
