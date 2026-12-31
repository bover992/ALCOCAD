/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_action_acad_hatch.h"

#include <algorithm>
#include <cmath>

#include "lc_acadhatchtab.h"
#include "lc_acadribbon.h"
#include "lc_graphicviewport.h"
#include "qc_applicationwindow.h"
#include "rs_document.h"
#include "rs_graphicview.h"
#include "rs_hatch.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_preview.h"

LC_ActionAcadHatch::LC_ActionAcadHatch(LC_ActionContext* actionContext)
    : LC_UndoableDocumentModificationAction("ActionDrawHatch", actionContext, RS2::ActionDrawHatch) {
}

LC_ActionAcadHatch::~LC_ActionAcadHatch() {
    if (m_tab) m_tab->close();
}

void LC_ActionAcadHatch::init(const int status) {
    if (status >= PickPoint && m_tab == nullptr && !m_closing) {
        if (auto* window = QC_ApplicationWindow::getAppWindow().get()) {
            if (auto* ribbon = window->findChild<LC_AcadRibbon*>()) {
                m_tab = new LC_AcadHatchTab(ribbon);
                connect(m_tab, &LC_AcadHatchTab::settingsChanged, this, &LC_ActionAcadHatch::refreshPreview);
                connect(m_tab, &LC_AcadHatchTab::pickPoint, this, [this]() { setStatus(PickPoint); });
                connect(m_tab, &LC_AcadHatchTab::selectObjects, this, [this]() { setStatus(SelectObjects); });
                connect(m_tab, &LC_AcadHatchTab::matchHatch, this, [this]() { setStatus(MatchHatch); });
                connect(m_tab, &LC_AcadHatchTab::undoRequested, this, &LC_ActionAcadHatch::undoLast);
                connect(m_tab, &LC_AcadHatchTab::closeRequested, this, &LC_ActionAcadHatch::apply, Qt::QueuedConnection);
            }
        }
    }
    LC_UndoableDocumentModificationAction::init(status);
    if (m_tab != nullptr) {
        if (status < PickPoint) m_tab->close();
        else m_tab->setMode(status == PickPoint ? 0 : status == SelectObjects ? 1 : 2);
    }
}

void LC_ActionAcadHatch::prepareFinder() {
    // Come AutoCAD si guardano gli oggetti visibili sullo schermo.
    const RS_Vector p = m_viewport->toWorldFromUi(0, 0);
    const RS_Vector q = m_viewport->toWorldFromUi(m_viewport->getWidth(), m_viewport->getHeight());
    const RS_Vector lo = RS_Vector::minimum(p, q), hi = RS_Vector::maximum(p, q);
    if (m_finder != nullptr && lo.distanceTo(m_lo) < 1.0e-9 && hi.distanceTo(m_hi) < 1.0e-9) return;
    m_lo = lo;
    m_hi = hi;
    m_finder = std::make_unique<LC_RegionFinder>(lo.distanceTo(hi) * 1.0e-6);
    m_finder->addTree(*m_document, lo, hi);
    m_finder->build();
    m_face = -1;
    m_hover.clear();
}

void LC_ActionAcadHatch::updateObjectRegions() {
    m_objectRegions.clear();
    if (m_objects.isEmpty()) return;
    RS_Vector lo = m_objects.first()->getMin(), hi = m_objects.first()->getMax();
    for (const RS_Entity* e : m_objects) {
        lo = RS_Vector::minimum(lo, e->getMin());
        hi = RS_Vector::maximum(hi, e->getMax());
    }
    LC_RegionFinder finder(lo.distanceTo(hi) * 1.0e-6);
    for (const RS_Entity* e : m_objects) finder.add(e, RS_Vector(false), RS_Vector(false));
    finder.build();
    m_objectRegions = finder.outlines();
}

std::vector<LC_RegionFinder::Region> LC_ActionAcadHatch::chosen() const {
    std::vector<LC_RegionFinder::Region> all = m_regions;
    all.insert(all.end(), m_objectRegions.begin(), m_objectRegions.end());
    return all;
}

RS_Hatch* LC_ActionAcadHatch::makeHatch(const std::vector<LC_RegionFinder::Region>& regions) const {
    if (regions.empty() || m_tab == nullptr) return nullptr;
    const LC_AcadHatchTab::Settings s = m_tab->settings();
    RS_HatchData data(s.pattern == "SOLID", s.scale, RS_Math::deg2rad(s.angle), s.pattern);
    data.families = s.families;
    auto* hatch = new RS_Hatch(m_document, data);
    RS_Pen pen = m_document->getActivePen();
    if (s.ownColor) pen.setColor(s.color);
    hatch->setPen(pen);
    hatch->setLayerToActive();
    for (const LC_RegionFinder::Region& region : regions) {
        for (const LC_RegionFinder::Loop& loop : region) {
            auto* contour = new RS_EntityContainer(hatch);
            contour->setPen(RS_Pen(RS2::FlagInvalid));
            RS_Vector first{false}, last{false};
            const auto join = [&](const RS_Vector& to) {
                if (last.valid && last.distanceTo(to) > 1.0e-12 * (1.0 + to.magnitude())) contour->addEntity(new RS_Line(contour, last, to));
            };
            for (const LC_RegionFinder::Piece& piece : loop) {
                RS_Entity* e = LC_RegionFinder::entityOf(piece);
                e->reparent(contour);
                e->setPen(RS_Pen(RS2::FlagInvalid));
                join(e->getStartpoint());
                if (!first.valid) first = e->getStartpoint();
                last = e->getEndpoint();
                contour->addEntity(e);
            }
            join(first);
            hatch->addEntity(contour);
        }
    }
    if (!hatch->validate()) {
        delete hatch;
        return nullptr;
    }
    hatch->update();
    return hatch;
}

void LC_ActionAcadHatch::showPreview() {
    std::vector<LC_RegionFinder::Region> regions = chosen();
    if (getStatus() == PickPoint && !m_hover.empty()) regions.push_back(m_hover);
    if (RS_Hatch* hatch = makeHatch(regions)) m_preview->addEntity(hatch);
}

void LC_ActionAcadHatch::refreshPreview() {
    deletePreview();
    showPreview();
    drawPreview();
}

void LC_ActionAcadHatch::onMouseMoveEvent(const int status, const LC_MouseEvent* e) {
    if (status == PickPoint) {
        prepareFinder();
        const int face = m_finder->faceAt(e->graphPoint);
        if (face != m_face) {
            m_face = face;
            m_hover.clear();
            if (face >= 0) {
                m_hover = m_finder->region(face, e->graphPoint);
                // Area gia' scelta: niente seconda passata sopra la prima.
                for (const auto& region : m_regions) {
                    if (!region.empty() && !m_hover.empty()
                        && std::abs(LC_RegionFinder::area(region.front()) - LC_RegionFinder::area(m_hover.front())) < 1.0e-9 * (1.0 + LC_RegionFinder::area(region.front()))
                        && LC_RegionFinder::contains(LC_RegionFinder::polygonOf(region.front()), e->graphPoint)) {
                        m_hover.clear();
                    }
                }
            }
        }
    } else {
        deleteSnapper();
        const RS_Entity* en = catchAndDescribe(e);
        if (en != nullptr && (status == SelectObjects) != (en->rtti() == RS2::EntityHatch)) highlightHover(en);
        for (RS_Entity* object : m_objects) highlightSelected(object);
    }
    showPreview();
}

void LC_ActionAcadHatch::onMouseLeftButtonRelease(const int status, const LC_MouseEvent* e) {
    switch (status) {
        case PickPoint: {
            prepareFinder();
            const int face = m_finder->faceAt(e->graphPoint);
            LC_RegionFinder::Region region = face >= 0 ? m_finder->region(face, e->graphPoint) : LC_RegionFinder::Region{};
            if (region.empty()) {
                commandMessage(tr("Impossibile determinare un contorno chiuso. Il punto dev'essere dentro un'area chiusa e visibile per intero."));
                break;
            }
            const bool again = std::any_of(m_regions.begin(), m_regions.end(), [&](const auto& r) {
                return LC_RegionFinder::contains(LC_RegionFinder::polygonOf(r.front()), e->graphPoint)
                    && std::abs(LC_RegionFinder::area(r.front()) - LC_RegionFinder::area(region.front())) < 1.0e-9 * (1.0 + LC_RegionFinder::area(r.front()));
            });
            if (!again) m_regions.push_back(std::move(region));
            m_hover.clear();
            refreshPreview();
            updateActionPrompt();
            break;
        }
        case SelectObjects: {
            RS_Entity* en = catchEntityByEvent(e);
            if (en == nullptr || en->rtti() == RS2::EntityHatch) break;
            if (!m_objects.removeOne(en)) m_objects << en;
            updateObjectRegions();
            if (m_objectRegions.empty()) commandMessage(tr("Gli oggetti selezionati non formano ancora un contorno chiuso."));
            refreshPreview();
            break;
        }
        case MatchHatch: {
            const RS_Entity* en = catchEntityByEvent(e);
            if (en == nullptr || en->rtti() != RS2::EntityHatch) {
                commandMessage(tr("Selezionare un tratteggio."));
                break;
            }
            const RS_HatchData data = static_cast<const RS_Hatch*>(en)->getData();
            if (m_tab != nullptr) {
                LC_AcadHatchTab::Settings s = m_tab->settings();
                s.pattern = static_cast<const RS_Hatch*>(en)->isSolid() ? QStringLiteral("SOLID") : data.pattern.toUpper();
                s.angle = RS_Math::rad2deg(data.angle);
                s.scale = data.scale;
                s.families = data.families;
                m_tab->setSettings(s);
            }
            setStatus(PickPoint);
            break;
        }
        default:
            break;
    }
}

void LC_ActionAcadHatch::onMouseRightButtonRelease(int, const LC_MouseEvent*) {
    apply();
}

bool LC_ActionAcadHatch::acadEnter() {
    if (getStatus() == MatchHatch) {
        setStatus(PickPoint);
        return true;
    }
    apply();
    return true;
}

void LC_ActionAcadHatch::apply() {
    if (m_closing) return;
    m_closing = true;
    deletePreviewAndHighlights();
    m_hover.clear();
    if (!chosen().empty()) trigger();
    setStatus(-1);
}

bool LC_ActionAcadHatch::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    RS_Hatch* hatch = makeHatch(chosen());
    if (hatch == nullptr) {
        commandMessage(tr("Impossibile tratteggiare il contorno."));
        return false;
    }
    if (hatch->getUpdateError() == RS_Hatch::HATCH_TOO_DENSE) {
        commandMessage(tr("Il motivo è troppo fitto per quest'area: aumentare la scala del tratteggio."));
    }
    ctx += hatch;
    ctx.dontSetActiveLayerAndPen();
    return true;
}

void LC_ActionAcadHatch::undoLast() {
    if (getStatus() == SelectObjects && !m_objects.isEmpty()) {
        m_objects.removeLast();
        updateObjectRegions();
    } else if (!m_regions.empty()) {
        m_regions.pop_back();
    } else if (!m_objects.isEmpty()) {
        m_objects.removeLast();
        updateObjectRegions();
    }
    refreshPreview();
}

bool LC_ActionAcadHatch::doProcessCommand(int, const QString& command) {
    const QString c = command.trimmed().toLower();
    if (c == "s" || c == "seleziona" || c == "seleziona oggetti" || c == "_s") {
        setStatus(SelectObjects);
    } else if (c == "p" || c == "punto" || c == "selezionare punto interno" || c == "_k") {
        setStatus(PickPoint);
    } else if (c == "a" || c == "annulla" || c == "_u") {
        undoLast();
    } else if (c == "c" || c == "corrispondenza") {
        setStatus(MatchHatch);
    } else {
        return false;
    }
    return true;
}

void LC_ActionAcadHatch::updateActionPrompt() {
    switch (getStatus()) {
        case PickPoint:
            updatePromptTRCancel(tr("Selezionare punto interno o [Seleziona oggetti/Annulla/Corrispondenza]"));
            break;
        case SelectObjects:
            updatePromptTRCancel(tr("Selezionare oggetti o [selezionare Punto interno/Annulla/Corrispondenza]"));
            break;
        case MatchHatch:
            updatePromptTRCancel(tr("Selezionare il tratteggio da cui copiare le proprietà"));
            break;
        default:
            updatePrompt();
            break;
    }
}

RS2::CursorType LC_ActionAcadHatch::doGetMouseCursor(const int status) {
    return status == PickPoint ? RS2::CadCursor : RS2::SelectCursor;
}
