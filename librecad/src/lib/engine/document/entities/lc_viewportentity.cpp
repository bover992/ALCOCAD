/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_viewportentity.h"

#include <algorithm>
#include <cmath>

#include "drw_entities.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_painter.h"

namespace {
constexpr int DISPLAY_LOCKED = 0x4000;  // codice 90 del VIEWPORT
}

LC_ViewportEntity::LC_ViewportEntity(RS_EntityContainer* parent, const LC_PaperViewport& data)
    : RS_EntityContainer(parent, true), m_data(data) {
    if (m_data.source != nullptr) m_locked = (m_data.source->statusFlags & DISPLAY_LOCKED) != 0;
    update();
}

RS_Entity* LC_ViewportEntity::clone() const {
    auto* copy = new LC_ViewportEntity(getParent(), m_data);
    copy->m_frozenLayers = m_frozenLayers;
    copy->m_locked = m_locked;
    copy->m_scaleHint = m_scaleHint;
    copy->setPen(getPen(false));
    copy->setLayer(getLayer(false));
    copy->setVisible(getFlag(RS2::FlagVisible));
    copy->setSelectionFlag(isSelected());
    return copy;
}

void LC_ViewportEntity::setData(const LC_PaperViewport& data) {
    m_data = data;
    update();
}

void LC_ViewportEntity::update() {
    clear();
    const RS_Vector a = m_data.paperMin(), b = m_data.paperMax();
    const RS_Vector c[4]{a, {b.x, a.y}, b, {a.x, b.y}};
    for (int i = 0; i < 4; ++i) {
        auto* line = new RS_Line(this, c[i], c[(i + 1) % 4]);
        line->setPen(RS_Pen(RS2::FlagInvalid));
        line->setLayer(nullptr);
        line->setSelectionFlag(isSelected());
        addEntity(line);
    }
    calculateBorders();
}

void LC_ViewportEntity::draw(RS_Painter* painter) {
    RS_EntityContainer::draw(painter);
    if (!m_active) return;
    // Come in AutoCAD la finestra attiva ha il bordo spesso.
    double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
    painter->toGui(m_data.paperMin(), x1, y1);
    painter->toGui(m_data.paperMax(), x2, y2);
    painter->QPainter::save();
    painter->QPainter::setPen(QPen(QColor(0x20, 0x20, 0x20), 3.0));
    painter->QPainter::setBrush(Qt::NoBrush);
    painter->QPainter::drawRect(QRectF(QPointF(x1, y1), QPointF(x2, y2)).normalized());
    painter->QPainter::restore();
}

RS_VectorSolutions LC_ViewportEntity::getRefPoints() const {
    const RS_Vector a = m_data.paperMin(), b = m_data.paperMax();
    return RS_VectorSolutions({a, {b.x, a.y}, b, {a.x, b.y}, m_data.center});
}

RS_Vector LC_ViewportEntity::toView(const RS_Vector& paper) const {
    const double s = m_data.scale();
    return s > 0.0 ? m_data.viewCenter + (paper - m_data.center) * (1.0 / s) : m_data.viewCenter;
}

void LC_ViewportEntity::setScale(const double scale) {
    if (scale > 1.0e-12) m_data.viewHeight = m_data.height / scale;
}

void LC_ViewportEntity::zoomAt(const RS_Vector& paper, const double ratio) {
    if (!(ratio > 0.0)) return;
    const double height = m_data.viewHeight / ratio;
    if (height < 1.0e-6 || height > 1.0e12) return;
    const RS_Vector fixed = toView(paper);
    m_data.viewCenter = fixed + (m_data.viewCenter - fixed) * (1.0 / ratio);
    m_data.viewHeight = height;
}

void LC_ViewportEntity::pan(const RS_Vector& paperOffset) {
    if (const double s = m_data.scale(); s > 0.0) m_data.viewCenter = m_data.viewCenter - paperOffset * (1.0 / s);
}

void LC_ViewportEntity::fit(const RS_Vector& lo, const RS_Vector& hi) {
    if (!lo.valid || !hi.valid || m_data.width <= 0.0 || m_data.height <= 0.0) return;
    m_data.viewCenter = (lo + hi) * 0.5;
    const double w = std::max(hi.x - lo.x, 1.0e-6), h = std::max(hi.y - lo.y, 1.0e-6);
    m_data.viewHeight = std::max(h, w * m_data.height / m_data.width) * 1.02;
}

void LC_ViewportEntity::setFrame(const RS_Vector& a, const RS_Vector& b) {
    const RS_Vector lo = RS_Vector::minimum(a, b), hi = RS_Vector::maximum(a, b);
    if (hi.x - lo.x < 0.5 || hi.y - lo.y < 0.5) return;  // mezzo millimetro
    const double s = m_data.scale();
    const RS_Vector center = (lo + hi) * 0.5;
    m_data.viewCenter = toView(center);
    m_data.center = center;
    m_data.width = hi.x - lo.x;
    m_data.height = hi.y - lo.y;
    if (s > 0.0) m_data.viewHeight = m_data.height / s;
    update();
}

void LC_ViewportEntity::move(const RS_Vector& offset) {
    m_data.center = m_data.center + offset;
    update();
}

void LC_ViewportEntity::rotate(const RS_Vector& center, const double angle) {
    rotate(center, RS_Vector(angle));
}

void LC_ViewportEntity::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    m_data.center.rotate(center, angleVector);
    // Il contorno resta dritto; a un quarto di giro base e altezza si scambiano.
    if (std::abs(angleVector.y) > 0.9999) {
        const double s = m_data.scale();
        std::swap(m_data.width, m_data.height);
        if (s > 0.0) m_data.viewHeight = m_data.height / s;
    }
    update();
}

void LC_ViewportEntity::scale(const RS_Vector& center, const RS_Vector& factor) {
    m_data.center.scale(center, factor);
    m_data.width *= std::abs(factor.x);
    m_data.height *= std::abs(factor.y);
    update();
}

void LC_ViewportEntity::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    m_data.center.mirror(axisPoint1, axisPoint2);
    update();
}

void LC_ViewportEntity::moveRef(const RS_Vector& ref, const RS_Vector& offset) {
    const RS_Vector a = m_data.paperMin(), b = m_data.paperMax();
    const double eps = 1.0e-6 + 1.0e-9 * ref.magnitude();
    if (ref.distanceTo(m_data.center) < eps) {
        move(offset);
        return;
    }
    const RS_Vector c[4]{a, {b.x, a.y}, b, {a.x, b.y}};
    for (int i = 0; i < 4; ++i) {
        if (ref.distanceTo(c[i]) < eps) {
            setFrame(c[i] + offset, c[(i + 2) % 4]);
            return;
        }
    }
}

void LC_ViewportEntity::stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) {
    const RS_Vector lo = RS_Vector::minimum(firstCorner, secondCorner), hi = RS_Vector::maximum(firstCorner, secondCorner);
    RS_Vector a = m_data.paperMin(), b = m_data.paperMax();
    const auto in = [&](const double x, const double y) { return x >= lo.x && x <= hi.x && y >= lo.y && y <= hi.y; };
    const bool aa = in(a.x, a.y), ba = in(b.x, a.y), bb = in(b.x, b.y), ab = in(a.x, b.y);
    if (aa && ba && bb && ab) {
        move(offset);
        return;
    }
    if (aa || ab) a.x += offset.x;
    if (ba || bb) b.x += offset.x;
    if (aa || ba) a.y += offset.y;
    if (ab || bb) b.y += offset.y;
    setFrame(a, b);
}
