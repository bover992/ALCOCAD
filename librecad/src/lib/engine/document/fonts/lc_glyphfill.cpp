/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_glyphfill.h"

#include <QBrush>
#include <QPainterPath>
#include <QPolygonF>
#include <algorithm>

#include "rs_painter.h"
#include "rs_pen.h"

LC_GlyphFill::LC_GlyphFill(RS_EntityContainer* parent, std::vector<std::vector<RS_Vector>> contours)
    : RS_Solid(parent, RS_SolidData()), m_contours(std::move(contours)) {
    syncCorners();
}

RS_Entity* LC_GlyphFill::clone() const {
    auto* c = new LC_GlyphFill(*this);
    c->initId();
    return c;
}

void LC_GlyphFill::syncCorners() {
    calculateBorders();
    if (!getMin().valid || !getMax().valid) {
        return;
    }
    // Gli angoli del solido seguono l'ingombro della lettera.
    m_data = RS_SolidData(RS_Vector(getMin().x, getMin().y), RS_Vector(getMax().x, getMin().y),
                             RS_Vector(getMin().x, getMax().y), RS_Vector(getMax().x, getMax().y));
}

void LC_GlyphFill::calculateBorders() {
    RS_Vector mn(RS_MAXDOUBLE, RS_MAXDOUBLE);
    RS_Vector mx(RS_MINDOUBLE, RS_MINDOUBLE);
    bool any = false;
    for (const auto& c : m_contours) {
        for (const RS_Vector& p : c) {
            mn.x = std::min(mn.x, p.x);
            mn.y = std::min(mn.y, p.y);
            mx.x = std::max(mx.x, p.x);
            mx.y = std::max(mx.y, p.y);
            any = true;
        }
    }
    if (any) {
        m_minV = mn;
        m_maxV = mx;
    } else {
        m_minV = RS_Vector(false);
        m_maxV = RS_Vector(false);
    }
}

void LC_GlyphFill::move(const RS_Vector& offset) {
    for (auto& c : m_contours) {
        for (RS_Vector& p : c) {
            p.move(offset);
        }
    }
    syncCorners();
}

void LC_GlyphFill::rotate(const RS_Vector& center, const double angle) {
    rotate(center, RS_Vector(angle));
}

void LC_GlyphFill::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    for (auto& c : m_contours) {
        for (RS_Vector& p : c) {
            p.rotate(center, angleVector);
        }
    }
    syncCorners();
}

void LC_GlyphFill::scale(const RS_Vector& center, const RS_Vector& factor) {
    for (auto& c : m_contours) {
        for (RS_Vector& p : c) {
            p.scale(center, factor);
        }
    }
    syncCorners();
}

void LC_GlyphFill::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    for (auto& c : m_contours) {
        for (RS_Vector& p : c) {
            p.mirror(axisPoint1, axisPoint2);
        }
    }
    syncCorners();
}

void LC_GlyphFill::draw(RS_Painter* painter) {
    if (painter == nullptr || m_contours.empty()) {
        return;
    }
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const auto& c : m_contours) {
        if (c.size() < 3) {
            continue;
        }
        QPolygonF poly;
        poly.reserve(static_cast<int>(c.size()));
        for (const RS_Vector& p : c) {
            double x = 0.0;
            double y = 0.0;
            painter->toGui(p, x, y);
            poly << QPointF(x, y);
        }
        poly << poly.first();
        path.addPolygon(poly);
    }
    painter->save();
    QBrush brush(painter->getPen().getColor(), Qt::SolidPattern);
    painter->setBrush(brush);
    static_cast<QPainter*>(painter)->setPen(Qt::NoPen);
    painter->drawPath(path);
    painter->restore();
}
