/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_action_acad_viewport.h"

#include <algorithm>
#include <cmath>

#include "lc_viewportentity.h"
#include "rs_document.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"

LC_ActionAcadViewport::LC_ActionAcadViewport(LC_ActionContext* actionContext)
    : LC_UndoableDocumentModificationAction("ActionDrawPaperViewport", actionContext, lc_acad::ActionDrawPaperViewport) {
}

void LC_ActionAcadViewport::init(const int status) {
    const RS_Graphic* graphic = m_document->getGraphic();
    if (status >= SetCorner1 && (graphic == nullptr || graphic->shownLayoutHandle() == 0)) {
        commandMessage(tr("** Comando consentito solo in un layout: aprire prima una scheda Layout **"));
        LC_UndoableDocumentModificationAction::init(-1);
        return;
    }
    LC_UndoableDocumentModificationAction::init(status);
}

bool LC_ActionAcadViewport::acadEnter() {
    if (getStatus() == SetCorner1) {
        fitSheet();
        return true;
    }
    return false;
}

void LC_ActionAcadViewport::pick(const RS_Vector& point) {
    if (getStatus() == SetCorner1) {
        m_a = point;
        moveRelativeZero(point);
        setStatus(SetCorner2);
        return;
    }
    m_b = point;
    if (std::abs(m_a.x - m_b.x) < 1.0e-3 || std::abs(m_a.y - m_b.y) < 1.0e-3) return;
    deletePreviewAndHighlights();
    trigger();
    setStatus(-1);
}

void LC_ActionAcadViewport::fitSheet() {
    const RS_Graphic* graphic = m_document->getGraphic();
    graphic->layoutSheetExtents(graphic->shownLayoutHandle(), m_a, m_b);
    const double margin = 0.03 * std::min(m_b.x - m_a.x, m_b.y - m_a.y);
    m_a = m_a + RS_Vector(margin, margin);
    m_b = m_b - RS_Vector(margin, margin);
    deletePreviewAndHighlights();
    trigger();
    setStatus(-1);
}

bool LC_ActionAcadViewport::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    RS_Graphic* graphic = m_document->getGraphic();
    LC_PaperViewport data;
    data.status = 2;
    data.center = (m_a + m_b) * 0.5;
    data.width = std::abs(m_b.x - m_a.x);
    data.height = std::abs(m_b.y - m_a.y);
    data.viewCenter = RS_Vector(0.0, 0.0);
    data.viewHeight = data.height;
    auto* viewport = new LC_ViewportEntity(m_document, data);
    // Come in AutoCAD la finestra nuova inquadra tutto il modello.
    if (RS_EntityContainer* model = graphic->modelSpaceEntities(); model != nullptr && model->count() > 0) {
        model->calculateBorders();
        viewport->fit(model->getMin(), model->getMax());
    }
    ctx += viewport;
    return true;
}

void LC_ActionAcadViewport::onMouseMoveEvent(const int status, const LC_MouseEvent* e) {
    if (status != SetCorner2) return;
    const RS_Vector b = e->snapPoint;
    const RS_Vector c[4]{m_a, {b.x, m_a.y}, b, {m_a.x, b.y}};
    for (int i = 0; i < 4; ++i) previewLine(c[i], c[(i + 1) % 4]);
}

void LC_ActionAcadViewport::onMouseLeftButtonRelease(int, const LC_MouseEvent* e) {
    pick(e->snapPoint);
}

void LC_ActionAcadViewport::onMouseRightButtonRelease(int, const LC_MouseEvent*) {
    deletePreviewAndHighlights();
    setStatus(-1);
}

void LC_ActionAcadViewport::onCoordinateEvent(int, bool, const RS_Vector& pos) {
    pick(pos);
}

bool LC_ActionAcadViewport::doProcessCommand(const int status, const QString& command) {
    const QString c = command.trimmed().toLower();
    if (status == SetCorner1 && (c == "a" || c == "adatta" || c == "_f")) {
        fitSheet();
        return true;
    }
    return false;
}

void LC_ActionAcadViewport::updateActionPrompt() {
    switch (getStatus()) {
        case SetCorner1:
            updatePromptTRCancel(tr("Specificare angolo della finestra o [Adatta] <Adatta>"));
            break;
        case SetCorner2:
            updatePromptTRCancel(tr("Specificare angolo opposto"));
            break;
        default:
            updatePrompt();
            break;
    }
}

RS2::CursorType LC_ActionAcadViewport::doGetMouseCursor(int) {
    return RS2::CadCursor;
}
