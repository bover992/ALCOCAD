/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_action_acad_edit.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_document.h"
#include "rs_entitycontainer.h"
#include "rs_information.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_modification.h"
#include "rs_polyline.h"
#include "rs_settings.h"

namespace {
const EntityTypeList OFFSET_TYPES{RS2::EntityLine, RS2::EntityArc, RS2::EntityCircle, RS2::EntityPolyline,
                                  RS2::EntityEllipse, RS2::EntitySpline, RS2::EntitySplinePoints};
const EntityTypeList TRIM_TYPES{RS2::EntityLine, RS2::EntityArc, RS2::EntityCircle, RS2::EntityPolyline};
constexpr double TOL = 1.0e-7;

/** Oggetto intero (la polilinea, non un suo lato) del tipo giusto e su un layer non bloccato. */
bool isUsable(const RS_Entity* e, const EntityTypeList& types) {
    return e != nullptr && types.contains(e->rtti()) && !e->isLocked();
}
}

// ---------------------------------------------------------------- OFFSET

LC_ActionAcadOffset::LC_ActionAcadOffset(LC_ActionContext* actionContext)
    : LC_UndoableDocumentModificationAction("ActionModifyOffset", actionContext, RS2::ActionModifyOffset) {
    bool ok = false;
    const double d = LC_GET_ONE_STR("Modify", "AlcoOffsetDistance", "0").toDouble(&ok);
    m_distance = ok && d > 0.0 ? d : 0.0;
    commandMessage(tr("Impostazioni correnti: Cancellazione sorgente=No  Layer=Origine  OFFSETGAPTYPE=0"));
}

void LC_ActionAcadOffset::init(const int status) {
    if (status < SetDistance) {
        LC_UndoableDocumentModificationAction::init(status);
        return;
    }
    if (status <= SelectObject) m_entity = nullptr;
    LC_UndoableDocumentModificationAction::init(status);
}

void LC_ActionAcadOffset::setDistance(const double distance) {
    m_distance = distance;
    LC_SET_ONE("Modify", "AlcoOffsetDistance", QString::number(distance, 'g', 12));
    setStatus(SelectObject);
}

bool LC_ActionAcadOffset::acadEnter() {
    // Invio alla prima richiesta accetta il valore proposto tra < >.
    if (getStatus() == SetDistance) {
        setStatus(SelectObject);
        return true;
    }
    return false;
}

double LC_ActionAcadOffset::distanceFor(const RS_Vector& side) const {
    if (m_distance > 0.0) return m_distance;
    double dist = 0.0;
    m_entity->getNearestPointOnEntity(side, true, &dist);
    return dist;
}

void LC_ActionAcadOffset::makeOffset(const RS_Vector& side, const bool preview, LC_DocumentModificationBatch& ctx) const {
    RS_OffsetData data;
    data.distance = distanceFor(side);
    data.coord = side;
    data.number = 1;
    data.keepOriginals = true;
    data.useCurrentAttributes = false;
    data.useCurrentLayer = false;
    if (data.distance > RS_TOLERANCE) {
        RS_Modification::offset(data, {m_entity}, preview, ctx);
    }
    ctx.dontSetActiveLayerAndPen();
}

void LC_ActionAcadOffset::onMouseMoveEvent(const int status, const LC_MouseEvent* e) {
    switch (status) {
        case SetSecondPoint:
            previewLine(m_first, e->snapPoint);
            break;
        case SelectObject: {
            deleteSnapper();
            const RS_Entity* en = catchAndDescribe(e);
            if (isUsable(en, OFFSET_TYPES)) highlightHover(en);
            break;
        }
        case SetSide: {
            highlightSelected(m_entity);
            LC_DocumentModificationBatch ctx;
            makeOffset(e->snapPoint, true, ctx);
            previewEntitiesToAdd(ctx);
            break;
        }
        default:
            break;
    }
}

void LC_ActionAcadOffset::onMouseLeftButtonRelease(const int status, const LC_MouseEvent* e) {
    switch (status) {
        case SetDistance:
            m_first = e->snapPoint;
            moveRelativeZero(m_first);
            setStatus(SetSecondPoint);
            break;
        case SetSecondPoint: {
            const double d = m_first.distanceTo(e->snapPoint);
            if (d > RS_TOLERANCE) setDistance(d);
            break;
        }
        case SelectObject: {
            m_entity = catchEntityByEvent(e);
            if (isUsable(m_entity, OFFSET_TYPES)) {
                setStatus(SetSide);
            } else {
                if (m_entity != nullptr) commandMessage(tr("Impossibile eseguire l'offset di questo oggetto."));
                m_entity = nullptr;
            }
            break;
        }
        case SetSide:
            m_side = e->snapPoint;
            trigger();
            break;
        default:
            break;
    }
}

void LC_ActionAcadOffset::onMouseRightButtonRelease(int, const LC_MouseEvent*) {
    // Come in AutoCAD Invio (o tasto destro) chiude il comando.
    deletePreviewAndHighlights();
    setStatus(-1);
}

bool LC_ActionAcadOffset::doProcessCommand(const int status, const QString& command) {
    const QString c = command.trimmed().toLower();
    if (status == SetDistance || status == SetSecondPoint) {
        if (c == "p" || c == "punto" || c == "_t") {
            setDistance(0.0);
            return true;
        }
        if (c == "c" || c == "cancella" || c == "_e") {
            m_erase = !m_erase;
            commandMessage(m_erase ? tr("Cancellare l'oggetto sorgente dopo l'offset: Sì")
                                   : tr("Cancellare l'oggetto sorgente dopo l'offset: No"));
            return true;
        }
        bool ok = false;
        const double d = RS_Math::eval(command, &ok);
        if (ok && d > RS_TOLERANCE) {
            setDistance(d);
            return true;
        }
        if (ok) {
            commandMessage(tr("Il valore deve essere positivo e diverso da zero."));
            return true;
        }
        return false;
    }
    if (c == "e" || c == "esci" || c == "_e") {
        deletePreviewAndHighlights();
        setStatus(-1);
        return true;
    }
    if (status == SetSide && (c == "mu" || c == "multiplo" || c == "_m")) {
        m_multiple = true;
        updateActionPrompt();
        return true;
    }
    return false;
}

bool LC_ActionAcadOffset::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    makeOffset(m_side, false, ctx);
    if (ctx.entitiesToAdd.isEmpty()) {
        commandMessage(tr("Impossibile eseguire l'offset dell'oggetto."));
        return false;
    }
    m_created = ctx.entitiesToAdd.last();
    if (m_erase) ctx -= m_entity;
    return true;
}

void LC_ActionAcadOffset::doTriggerCompletion(const bool success) {
    if (m_multiple && success) {
        m_entity = m_created;
        setStatus(SetSide);
    } else {
        m_entity = nullptr;
        setStatus(SelectObject);
    }
}

void LC_ActionAcadOffset::updateActionPrompt() {
    switch (getStatus()) {
        case SetDistance:
            updatePromptTRCancel(tr("Specificare distanza di offset o [Punto/Cancella] <%1>")
                                     .arg(m_distance > 0.0 ? QString::number(m_distance, 'f', 4) : tr("Punto")));
            break;
        case SetSecondPoint:
            updatePromptTRCancel(tr("Specificare secondo punto"));
            break;
        case SelectObject:
            updatePromptTRCancel(tr("Selezionare oggetto di cui eseguire l'offset o [Esci] <Esci>"));
            break;
        case SetSide:
            if (m_distance > 0.0) {
                updatePromptTRCancel(tr("Specificare punto sul lato di cui eseguire l'offset o [Esci/MUltiplo] <Esci>"));
            } else {
                updatePromptTRCancel(tr("Specificare il punto attraverso cui passare o [Esci/MUltiplo] <Esci>"));
            }
            break;
        default:
            updatePrompt();
            break;
    }
}

RS2::CursorType LC_ActionAcadOffset::doGetMouseCursor(const int status) {
    return status == SelectObject ? RS2::SelectCursor : RS2::CadCursor;
}

// ---------------------------------------------------------------- TAGLIA / ESTENDI

RS_Vector LC_ActionAcadTrim::Segment::at(const double f) const {
    if (!arc) return a + (b - a) * f;
    return center + RS_Vector::polar(radius, start + sweep * f);
}

LC_ActionAcadTrim::Segment LC_ActionAcadTrim::Segment::sub(const double f0, const double f1) const {
    Segment s = *this;
    s.a = at(f0);
    s.b = at(f1);
    s.start = start + sweep * f0;
    s.sweep = sweep * (f1 - f0);
    return s;
}

double LC_ActionAcadTrim::Segment::fraction(const RS_Vector& p) const {
    if (!arc) {
        const RS_Vector d = b - a;
        const double l2 = d.squared();
        return l2 > 0.0 ? RS_Vector::dotP(p - a, d) / l2 : 0.0;
    }
    double angle = center.angleTo(p) - start;
    if (sweep < 0.0) angle = -angle;
    angle = std::fmod(angle, 2.0 * M_PI);
    if (angle < 0.0) angle += 2.0 * M_PI;
    // Un punto appena prima dell'inizio non deve risultare a fine giro.
    if (angle > 2.0 * M_PI - 1.0e-9) angle = 0.0;
    return angle / std::abs(sweep);
}

double LC_ActionAcadTrim::Segment::length() const {
    return arc ? radius * std::abs(sweep) : a.distanceTo(b);
}

double LC_ActionAcadTrim::Segment::bulge() const {
    return arc ? std::tan(sweep / 4.0) : 0.0;
}

LC_ActionAcadTrim::LC_ActionAcadTrim(LC_ActionContext* actionContext, const bool extend)
    : LC_UndoableDocumentModificationAction(extend ? "ActionModifyExtendAcad" : "ActionModifyTrim", actionContext,
                                            extend ? RS2::ActionModifyExtendAcad : RS2::ActionModifyTrim),
      m_extend(extend) {
    commandMessage(tr("Impostazioni correnti: proiezione=UCS, spigolo=Nessuna, modalità=Rapida"));
}

void LC_ActionAcadTrim::init(const int status) {
    m_entity = nullptr;
    LC_UndoableDocumentModificationAction::init(status);
}

namespace {
bool segmentOf(const RS_Entity* e, LC_ActionAcadTrim::Segment& s) {
    if (e->rtti() == RS2::EntityLine) {
        s.arc = false;
        s.a = e->getStartpoint();
        s.b = e->getEndpoint();
        return true;
    }
    if (e->rtti() == RS2::EntityArc) {
        const auto* arc = static_cast<const RS_Arc*>(e);
        s.arc = true;
        s.center = arc->getCenter();
        s.radius = arc->getRadius();
        s.start = arc->getAngle1();
        s.sweep = arc->isReversed() ? -arc->getAngleLength() : arc->getAngleLength();
        s.a = s.at(0.0);
        s.b = s.at(1.0);
        return true;
    }
    return false;
}

std::unique_ptr<RS_Entity> entityOf(const LC_ActionAcadTrim::Segment& s) {
    if (!s.arc) return std::make_unique<RS_Line>(nullptr, RS_LineData(s.a, s.b));
    if (std::abs(s.sweep) > 2.0 * M_PI - 1.0e-9)
        return std::make_unique<RS_Circle>(nullptr, RS_CircleData(s.center, s.radius));
    return std::make_unique<RS_Arc>(nullptr, RS_ArcData(s.center, s.radius, RS_Math::correctAngle(s.start),
                                                        RS_Math::correctAngle(s.start + s.sweep), s.sweep < 0.0));
}
}

bool LC_ActionAcadTrim::toPath(const RS_Entity* e, Path& path, bool& closed) {
    closed = false;
    if (e->rtti() == RS2::EntityCircle) {
        const auto* c = static_cast<const RS_Circle*>(e);
        Segment s;
        s.arc = true;
        s.center = c->getCenter();
        s.radius = c->getRadius();
        s.sweep = 2.0 * M_PI;
        s.a = s.b = s.at(0.0);
        path.push_back(s);
        closed = true;
        return s.radius > TOL;
    }
    if (e->rtti() == RS2::EntityPolyline) {
        const auto* pl = static_cast<const RS_Polyline*>(e);
        closed = pl->isClosed();
        for (const RS_Entity* child : *pl) {
            Segment s;
            if (!segmentOf(child, s)) return false;  // tratti ellittici: non gestiti
            if (s.length() > TOL) path.push_back(s);
        }
        return !path.empty();
    }
    Segment s;
    if (!segmentOf(e, s)) return false;
    path.push_back(s);
    return true;
}

LC_ActionAcadTrim::Path LC_ActionAcadTrim::slice(const Path& path, const double t0, const double t1) {
    Path result;
    const int n = static_cast<int>(path.size());
    for (int i = std::max(0, static_cast<int>(std::floor(t0))); i < n && i < t1; ++i) {
        const double f0 = std::max(0.0, t0 - i);
        const double f1 = std::min(1.0, t1 - i);
        if (f1 - f0 > 1.0e-12) {
            const Segment s = path[i].sub(f0, f1);
            if (s.length() > TOL) result.push_back(s);
        }
    }
    return result;
}

RS_Entity* LC_ActionAcadTrim::fromPath(const RS_Entity* source, const Path& path) {
    if (path.empty()) return nullptr;
    RS_Entity* result = nullptr;
    if (source->rtti() == RS2::EntityPolyline) {
        auto* pl = new RS_Polyline(nullptr);
        for (const Segment& s : path) pl->addVertex(s.a, s.bulge());
        pl->addVertex(path.back().b, 0.0);
        pl->endPolyline();
        result = pl;
    } else {
        result = entityOf(path.front()).release();
    }
    result->setPen(source->getPen(false));
    result->setLayer(source->getLayer(false));
    result->calculateBorders();
    return result;
}

std::vector<RS_Vector> LC_ActionAcadTrim::hits(const RS_Entity* source, const Segment& segment) const {
    std::vector<RS_Vector> result;
    const std::unique_ptr<RS_Entity> probe = entityOf(segment);
    probe->calculateBorders();
    const RS_Vector lo = probe->getMin() - RS_Vector(TOL, TOL), hi = probe->getMax() + RS_Vector(TOL, TOL);
    const std::function<void(const RS_Entity*)> visit = [&](const RS_Entity* e) {
        if (e == nullptr || e == source || e->isDeleted() || !e->isVisible()) return;
        switch (e->rtti()) {
            case RS2::EntityText: case RS2::EntityMText: case RS2::EntityHatch: case RS2::EntityPoint:
            case RS2::EntityImage: case RS2::EntitySolid:
                return;
            default:
                break;
        }
        if (RS2::isDimensionalEntity(e->rtti())) return;
        const RS_Vector mn = e->getMin(), mx = e->getMax();
        if (mn.x > hi.x || mn.y > hi.y || mx.x < lo.x || mx.y < lo.y) return;
        if (e->isContainer()) {
            for (const RS_Entity* child : *static_cast<const RS_EntityContainer*>(e)) visit(child);
            return;
        }
        for (const RS_Vector& v : RS_Information::getIntersection(probe.get(), e, true)) {
            if (v.valid) result.push_back(v);
        }
    };
    for (const RS_Entity* e : *m_document) visit(e);
    return result;
}

std::vector<double> LC_ActionAcadTrim::cuts(const RS_Entity* source, const Path& path, const bool closed) const {
    std::vector<double> t;
    const int n = static_cast<int>(path.size());
    for (int i = 0; i < n; ++i) {
        for (const RS_Vector& v : hits(source, path[i])) {
            t.push_back(i + std::clamp(path[i].fraction(v), 0.0, 1.0));
        }
        // La polilinea che attraversa se stessa si taglia anche li'.
        const std::unique_ptr<RS_Entity> mine = entityOf(path[i]);
        for (int j = 0; j < n; ++j) {
            const int gap = std::abs(i - j);
            if (gap < 2 || (closed && gap == n - 1)) continue;
            const std::unique_ptr<RS_Entity> other = entityOf(path[j]);
            for (const RS_Vector& v : RS_Information::getIntersection(mine.get(), other.get(), true)) {
                if (v.valid) t.push_back(i + std::clamp(path[i].fraction(v), 0.0, 1.0));
            }
        }
    }
    std::sort(t.begin(), t.end());
    std::vector<double> unique;
    for (const double v : t) {
        if (unique.empty() || v - unique.back() > 1.0e-7) unique.push_back(v);
    }
    if (closed && unique.size() > 1 && unique.front() + n - unique.back() < 1.0e-7) unique.pop_back();
    return unique;
}

bool LC_ActionAcadTrim::compute(const RS_Entity* source, const RS_Vector& click, const bool extend,
                                std::vector<Path>& keep, Path& removed) const {
    Path path;
    bool closed = false;
    if (!toPath(source, path, closed)) return false;
    const double n = static_cast<double>(path.size());

    if (extend) {
        if (closed) return false;
        const bool atEnd = click.distanceTo(path.back().b) <= click.distanceTo(path.front().a);
        const Segment& last = atEnd ? path.back() : path.front();
        // Prolungamento del tratto di estremita', dalla parte del clic.
        Segment ray;
        const RS_Vector tip = atEnd ? last.b : last.a;
        if (last.arc) {
            ray = last;
            const double free = 2.0 * M_PI - std::abs(last.sweep) - 1.0e-6;
            if (free <= 0.0) return false;
            const double sign = last.sweep < 0.0 ? -1.0 : 1.0;
            ray.start = atEnd ? last.start + last.sweep : last.start;
            ray.sweep = atEnd ? sign * free : -sign * free;
        } else {
            const RS_Vector dir = atEnd ? last.b - last.a : last.a - last.b;
            const RS_Vector lo = m_document->getMin(), hi = m_document->getMax();
            const double reach = lo.distanceTo(hi) + tip.distanceTo(lo) + 1.0;
            ray.a = tip;
            ray.b = tip + dir * (reach / dir.magnitude());
        }
        double best = 2.0;
        const double eps = TOL / std::max(ray.length(), TOL);
        for (const RS_Vector& v : hits(source, ray)) {
            const double f = ray.fraction(v);
            if (f > eps * 10.0 && f < best) best = f;
        }
        if (best > 1.0) return false;
        removed.push_back(ray.sub(0.0, best));
        Segment& target = atEnd ? path.back() : path.front();
        if (target.arc) {
            const double extra = ray.sweep * best;
            if (atEnd) {
                target.sweep += extra;
            } else {
                target.start += extra;
                target.sweep -= extra;
            }
            target.a = target.at(0.0);
            target.b = target.at(1.0);
        } else if (atEnd) {
            target.b = ray.at(best);
        } else {
            target.a = ray.at(best);
        }
        keep.push_back(path);
        return true;
    }

    // Punto del clic lungo l'oggetto.
    double tc = 0.0, nearest = RS_MAXDOUBLE;
    for (size_t i = 0; i < path.size(); ++i) {
        const std::unique_ptr<RS_Entity> e = entityOf(path[i]);
        double d = RS_MAXDOUBLE;
        const RS_Vector p = e->getNearestPointOnEntity(click, true, &d);
        if (p.valid && d < nearest) {
            nearest = d;
            tc = i + std::clamp(path[i].fraction(p), 0.0, 1.0);
        }
    }
    std::vector<double> t = cuts(source, path, closed);
    if (closed) {
        if (t.empty()) {
            removed = path;
            return true;  // nessun limite: in modalita' rapida l'oggetto si cancella
        }
        if (t.size() < 2) return false;
        const auto up = std::upper_bound(t.begin(), t.end(), tc);
        const double hi = up == t.end() ? t.front() : *up;
        const double lo = up == t.begin() ? t.back() : *(up - 1);
        if (lo < hi) {
            removed = slice(path, lo, hi);
            Path rest = slice(path, hi, n);
            const Path head = slice(path, 0.0, lo);
            rest.insert(rest.end(), head.begin(), head.end());
            // Il cerchio resta un arco solo anche passando per l'angolo zero.
            if (source->rtti() == RS2::EntityCircle) {
                Segment s = path.front().sub(hi, 1.0);
                s.sweep = 2.0 * M_PI * (1.0 - hi + lo);
                s.b = s.at(1.0);
                rest = {s};
            }
            keep.push_back(rest);
        } else {
            keep.push_back(slice(path, hi, lo));
            removed = slice(path, lo, n);
            const Path head = slice(path, 0.0, hi);
            removed.insert(removed.end(), head.begin(), head.end());
        }
        return true;
    }
    t.erase(std::remove_if(t.begin(), t.end(), [n](const double v) { return v < 1.0e-7 || v > n - 1.0e-7; }), t.end());
    const auto up = std::upper_bound(t.begin(), t.end(), tc);
    const double lo = up == t.begin() ? 0.0 : *(up - 1);
    const double hi = up == t.end() ? n : *up;
    removed = slice(path, lo, hi);
    if (lo > 0.0) keep.push_back(slice(path, 0.0, lo));
    if (hi < n) keep.push_back(slice(path, hi, n));
    return true;
}

void LC_ActionAcadTrim::onMouseMoveEvent(int, const LC_MouseEvent* e) {
    deleteSnapper();
    const RS_Entity* en = catchAndDescribe(e);
    if (!isUsable(en, TRIM_TYPES)) return;
    std::vector<Path> keep;
    Path removed;
    if (!compute(en, e->graphPoint, m_extend != e->isShift, keep, removed)) return;
    // Anteprima: in evidenza il tratto che sparisce (o quello che si aggiunge).
    for (const Segment& s : removed) {
        const std::unique_ptr<RS_Entity> piece = entityOf(s);
        if (piece->rtti() == RS2::EntityCircle) {
            previewRefCircle(s.center, s.radius);
        } else if (s.arc) {
            previewRefArc(static_cast<const RS_Arc*>(piece.get())->getData());
        } else {
            previewRefLine(s.a, s.b);
        }
    }
}

void LC_ActionAcadTrim::onMouseLeftButtonRelease(int, const LC_MouseEvent* e) {
    m_entity = catchEntityByEvent(e);
    if (!isUsable(m_entity, TRIM_TYPES)) {
        m_entity = nullptr;
        return;
    }
    m_click = e->graphPoint;
    m_extendNow = m_extend != e->isShift;
    trigger();
    m_entity = nullptr;
}

void LC_ActionAcadTrim::onMouseRightButtonRelease(int, const LC_MouseEvent*) {
    deletePreviewAndHighlights();
    setStatus(-1);
}

bool LC_ActionAcadTrim::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    std::vector<Path> keep;
    Path removed;
    if (!compute(m_entity, m_click, m_extendNow, keep, removed)) {
        commandMessage(m_extendNow ? tr("L'oggetto non interseca alcun limite.")
                                   : tr("Impossibile tagliare l'oggetto in questo punto."));
        return false;
    }
    for (const Path& path : keep) {
        if (RS_Entity* piece = fromPath(m_entity, path)) ctx += piece;
    }
    ctx -= m_entity;
    ctx.dontSetActiveLayerAndPen();
    return true;
}

void LC_ActionAcadTrim::updateActionPrompt() {
    updatePromptTRCancel(m_extend
        ? tr("Selezionare l'oggetto da estendere o selezionare l'oggetto tenendo premuto il tasto MAIUSC per tagliarlo")
        : tr("Selezionare l'oggetto da tagliare o selezionare l'oggetto tenendo premuto il tasto MAIUSC per estenderlo"));
}

RS2::CursorType LC_ActionAcadTrim::doGetMouseCursor(int) {
    return RS2::SelectCursor;
}
