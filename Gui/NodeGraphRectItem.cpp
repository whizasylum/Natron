/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

#include "NodeGraphRectItem.h"

#include <algorithm> // min

#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>

NATRON_NAMESPACE_ENTER

NodeGraphRectItem::NodeGraphRectItem(QGraphicsItem *parent,
                                     int cornerRadiusPx)
: QGraphicsRectItem(parent)
, _cornerRadiusPx(cornerRadiusPx)
, _nodeBodyLook(false)
, _outlineInset(-1.)
{
}

void
NodeGraphRectItem::paint(QPainter *painter, const QStyleOptionGraphicsItem* /*option*/, QWidget* /*widget*/)
{
    if ( (_outlineInset >= 0.) && (brush().style() == Qt::SolidPattern) ) {
        const QRectF ring = rect().adjusted(_outlineInset, _outlineInset, -_outlineInset, -_outlineInset);
        const double radius = _cornerRadiusPx + 2.;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setPen( QPen(brush().color(), 2.) );
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(ring, radius, radius);
        painter->restore();

        return;
    }
    if ( !_nodeBodyLook || (brush().style() != Qt::SolidPattern) ) {
        painter->setPen( pen() );
        painter->setBrush( brush() );
        painter->drawRoundedRect(rect(), _cornerRadiusPx, _cornerRadiusPx);

        return;
    }

    const QColor c = brush().color();
    const QRectF r = rect();
    const QColor dark(44, 46, 52);
    const QColor lessDark(62, 64, 71);

    struct Mix
    {
        static QColor of(const QColor& a, const QColor& b, double t)
        {
            return QColor( (int)(a.red() + (b.red() - a.red()) * t + 0.5),
                           (int)(a.green() + (b.green() - a.green()) * t + 0.5),
                           (int)(a.blue() + (b.blue() - a.blue()) * t + 0.5) );
        }
    };

    QPainterPath path;
    path.addRoundedRect(r, _cornerRadiusPx, _cornerRadiusPx);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QLinearGradient body( r.topLeft(), r.bottomLeft() );
    body.setColorAt( 0., Mix::of(lessDark, c, 0.50) );
    body.setColorAt( 1., Mix::of(dark, c, 0.34) );
    painter->fillPath(path, body);

    const double bandHeight = std::min(r.height() / 5., 6.);
    painter->setClipPath(path, Qt::IntersectClip);
    painter->fillRect(QRectF(r.left(), r.top(), r.width(), bandHeight), c);
    painter->setClipping(false);

    painter->setPen( QPen(QColor(12, 12, 14), 1.) );
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path);
    painter->restore();
}

NATRON_NAMESPACE_EXIT
