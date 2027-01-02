/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2025 LibreCAD.org
 Copyright (C) 2025 sand1024

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

#include "lc_graphicviewrenderer.h"

#include <QApplication>
#include <QScreen>

#include "lc_graphicviewport.h"
#include "rs_graphic.h"
#include "lc_linemath.h"
#include "lc_overlayentitiescontainer.h"
#include "lc_ref_snap_circle.h"
#include "lc_ref_snap_construction_line.h"
#include "lc_ref_snap_entity.h"
#include "lc_ref_snap_line.h"
#include "lc_ref_snap_mark.h"
#include "rs_entity.h"
#include "rs_entitycontainer.h"
#include "rs_grid.h"
#include "rs_math.h"
#include "rs_painter.h"
#include "rs_settings.h"

namespace {
constexpr char const* g_drawingMdiWindowBackground = "#212830";
}

LC_GraphicViewRenderer::LC_GraphicViewRenderer(LC_GraphicViewport* viewport, QPaintDevice* d)
    : LC_WidgetViewPortRenderer(viewport, d) {
}

void LC_GraphicViewRenderer::loadSettings() {
    LC_WidgetViewPortRenderer::loadSettings();
    //increase grid point size on for DPI>96
    const auto dpiX = static_cast<int>(qApp->screens().front()->logicalDotsPerInch());
    // fixme - sand - potentially that should be something on higher layer
    m_isHiDpi = dpiX > 96;

    m_relZeroOptions.loadSettings();
    m_absZeroOptions.loadSettings();
    m_ucsMarkOptions.loadSettings();
    m_anglesBaseOptions.loadSettings();

    LC_GROUP("Appearance");
    {
        m_entityHandleHalfSize = LC_GET_INT("EntityHandleSize", 9) / 2;
        m_ignoreDraftForHighlight = LC_GET_BOOL("IgnoreDraftForHighlight", false);
        m_scaleLineWidth = !LC_GET_BOOL("DraftLinesMode", false);

        const QString draftMarkerFontName = LC_GET_STR("DraftMarkerFontName", "Verdana");
        const int draftMarkerFontSize = LC_GET_INT("DraftMarkerFontSize", 10);
        m_draftSignFont = QFont(draftMarkerFontName, draftMarkerFontSize);

        m_drawDrawSign = LC_GET_BOOL("ShowDraftModeMarker", true);
    }
    LC_GROUP_END();

    LC_GROUP("Render");
    {
        m_drawTextsAsDraftForPreview = LC_GET_BOOL("DrawTextsAsDraftInPreview", true);
        m_drawTextsAsDraftForPanning = LC_GET_BOOL("DrawTextsAsDraftInPanning", true);
    }
    LC_GROUP_END();

    LC_GROUP_GUARD("Colors");
    {
        const RS_Color background(LC_GET_STR("background", RS_Settings::BACKGROUND));
        if (background.isValid() && background.toIntColor() == RS_Color::Black) {
            setBackground(RS_Color(QColor(g_drawingMdiWindowBackground)), background);
        } else {
            setBackground(background);
        }
        m_colorSelectedEntity = RS_Color(LC_GET_STR("select", RS_Settings::SELECT));
        m_colorHighlightedEntity = RS_Color(LC_GET_STR("highlight", RS_Settings::HIGHLIGHT));
        m_colorStartHandle = RS_Color(LC_GET_STR("start_handle", RS_Settings::START_HANDLE));
        m_colorHangle = RS_Color(LC_GET_STR("handle", RS_Settings::HANDLE));
        m_colorEndHandleColor = RS_Color(LC_GET_STR("end_handle", RS_Settings::END_HANDLE));

        m_colorPreviewReferenceEntities = RS_Color(LC_GET_STR("previewReferencesColor", RS_Settings::PREVIEW_REF_COLOR));
        m_colorPreviewReferenceHighlightedEntities = RS_Color(LC_GET_STR("previewReferencesHighlightColor",
                                                                         RS_Settings::PREVIEW_REF_HIGHLIGHT_COLOR));

        m_colorVisualSnapGuideEntities = RS_Color(LC_GET_STR("VisualSnapGuideEntitiesColor", RS_Settings::VISUAL_SNAP_ENTITIES));
        m_colorVisualSnapVertexes = RS_Color(LC_GET_STR("VisualSnapVertexesColor", RS_Settings::VISUAL_SNAP_VERTEXES));
        m_colorVisualSnapProjectedSnap= RS_Color(LC_GET_STR("VisualSnapProjectedSnapColor", RS_Settings::VISUAL_SNAP_PROJECTED_SNAP));
        m_colorVisualSnapDocumentEntities= RS_Color(LC_GET_STR("VisualSnapDocumentEntitiesColor", RS_Settings::VISUAL_SNAP_DOCUMENT_ENTITIES));

        const QString& name = LC_GET_STR("draft_mode_marker", RS_Settings::SELECT);
        m_draftSignColor = RS_Color(name);
    } // colors group

    m_drawGrid = m_viewport->isGridOn();
}

void LC_GraphicViewRenderer::renderEntity(RS_Painter* painter, RS_Entity* e) {
    // ALCOCAD: un oggetto selezionato conserva colore e tipo di linea e ha dietro un alone
    // azzurro (SELECTIONEFFECT 1 di AutoCAD). Due passate, solo per l'oggetto principale.
    if (m_selectionPass == SelectionPass::None && e->getFlag(RS2::FlagSelected) && painter->shouldDrawSelected()
        && !m_inOverlayDrawing && !isDraftMode() && !m_viewport->isPanning()
        && e->rtti() != RS2::EntityHatch && !e->getFlag(RS2::FlagHatchChild) && e->rtti() != RS2::EntityImage) {
        for (const SelectionPass pass : {SelectionPass::Halo, SelectionPass::Object}) {
            m_selectionPass = pass;
            m_lastPaintEntityPen.setFlag(RS2::FlagInvalid);
            renderEntityPass(painter, e);
        }
        m_selectionPass = SelectionPass::None;
        m_lastPaintEntityPen.setFlag(RS2::FlagInvalid);
        return;
    }
    renderEntityPass(painter, e);
}

RS_Pen LC_GraphicViewRenderer::selectedPen(RS_Pen pen, const RS_Entity* e) const {
    const QColor halo(0x3d, 0x8b, 0xe0);
    const auto mix = [](const QColor& a, const QColor& b, const double t) {
        return RS_Color(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t),
                        int(a.blue() + (b.blue() - a.blue()) * t));
    };
    if (m_selectionPass == SelectionPass::Halo) {
        pen.setColor(mix(m_colorBackground.toQColor(), halo, 0.62));
        pen.setLineType(RS2::SolidLine);
        pen.setScreenWidth(std::max(pen.getScreenWidth(), 1.0) + 4.0);
        return pen;
    }
    if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast)
        || pen.getColor().colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance) {
        pen.setColor(m_colorForeground);
    }
    // Campiture e immagini non hanno alone: il colore vira verso l'azzurro.
    const RS_Entity* parent = e->getParent();
    if (m_selectionPass == SelectionPass::None || e->rtti() == RS2::EntityHatch
        || (parent != nullptr && parent->rtti() == RS2::EntityHatch)) {
        pen.setColor(mix(pen.getColor().toQColor(), halo, 0.5));
    }
    return pen;
}

void LC_GraphicViewRenderer::renderEntityPass(RS_Painter* painter, RS_Entity* e) {
    // check for selected entity drawing
    if (/*!e->isContainer() && */e->getFlag(RS2::FlagSelected) != painter->shouldDrawSelected()) {
        return;
    }
#ifdef DEBUG_RENDERING
    isVisibleTimer.start();
#endif
    // entity is not visible:
    const bool visible = e->isVisible();
#ifdef DEBUG_RENDERING
    isVisibleTime += isVisibleTimer.nsecsElapsed();
#endif
    if (!visible) {
        return;
    }

#ifdef DEBUG_RENDERING
    isConstructionTimer.start();
#endif
    const bool constructionEntity = e->isConstruction();
#ifdef DEBUG_RENDERING
    isConstructionTime += isConstructionTimer.nsecsElapsed();
#endif

    if (isOutsideOfBoundingClipRect(e, constructionEntity)) {
        return;
    }

    const RS2::EntityType entityType = e->rtti();
    if (isDraftMode()) {
        switch (entityType) {
            case RS2::EntityMText:
            case RS2::EntityText:
            case RS2::EntityImage:
                // set pen (color):
                setPenForDraftEntity(painter, e, false);
                e->drawDraft(painter);
                break;
            case RS2::EntityHatch:
                //skip hatches
                break;
            default:
                setPenForDraftEntity(painter, e, false);
                justDrawEntity(painter, e);
        }
    }
    else {
        // the code below is ugly as code for normal painting is duplicated.
        // however, it's intentional and made for perfromance reasons - to avoid additional checks or method calls during painting
        if (m_viewport->isPanning()) {
            switch (entityType) {
                case RS2::EntityMText:
                case RS2::EntityText: {
                    if (m_drawTextsAsDraftForPanning) {
                        setPenForDraftEntity(painter, e, false);
                        e->drawDraft(painter);
                    }
                    else {
                        // normal painting
                        if (m_scaleLineWidth) {
                            setPenForEntity(painter, e, false);
                        }
                        else {
                            setPenForDraftEntity(painter, e, false);
                        }
                        justDrawEntity(painter, e);
                    }
                    break;
                }
                default: {
                    // normal painting
                    // set pen (color):
                    if (m_scaleLineWidth) {
                        setPenForEntity(painter, e, false);
                    }
                    else {
                        setPenForDraftEntity(painter, e, false);
                    }
                    justDrawEntity(painter, e);
                }
                break;
            }
        }
        else {
            // normal painting
            // set pen (color):
            if (getLineWidthScaling()) {
                setPenForEntity(painter, e, false);
            }
            else {
                setPenForDraftEntity(painter, e, false);
            }
            justDrawEntity(painter, e);
        }
    }

    // draw reference points:
    if (e->getFlag(RS2::FlagSelected)) {
        // I grip si disegnano alla fine, sopra gli aloni degli altri oggetti.
        if (!e->isParentSelected() && m_selectionPass != SelectionPass::Halo) {
            m_gripEntities.push_back(e);
        }
    }
    //RS_DEBUG->print("RS_GraphicView::drawEntity() end");
}

void LC_GraphicViewRenderer::doDrawLayerBackground(RS_Painter* painter) {
    const RS_Pen penSaved = painter->getPen();

    RS_Grid* grid = m_viewport->getGrid();

    if (grid != nullptr) {
        if (m_drawGrid) {
            grid->calculateGrid();
            grid->drawGrid(painter);
        }
        else {
            grid->calculateSnapSettings();
        }
    }

    if (m_isHiDpi) {
        RS_Pen pen = penSaved;
        pen.setWidth(RS2::Width01);
        painter->setPen(pen);
    }

    if (isDraftMode() && m_drawDrawSign) {
        drawDraftSign(painter);
    }

    if (m_isHiDpi) {
        painter->setPen(penSaved);
    }

    if (m_absZeroOptions.extendAxisLines && qEnvironmentVariableIsSet("ALCOCAD_OLD_UCSICON")) {
        const double originPointX = m_viewport->toGuiX(0.0);
        const double originPointY = m_viewport->toGuiY(0.0);
        //ucs absolute zero, x and y axis
        m_overlayAbsZero.updateOrigin(originPointX, originPointY);
        m_overlayAbsZero.draw(painter);
    }
}

void LC_GraphicViewRenderer::drawLayerEntitiesOver(RS_Painter* painter) {
    for (const RS_Entity* e : m_gripEntities) {
        drawEntityReferencePoints(painter, e);
    }
    m_gripEntities.clear();
    if (m_graphic != nullptr) {
        // fixme - sand - support of preview in hatch dialog, yet probably it's better to use specialized version of view there...
        drawCoordinateSystems(painter);
    }
}

void LC_GraphicViewRenderer::doDrawLayerOverlays(RS_Painter* painter) {
    if (m_graphic != nullptr) {
        // fixme - sand - again, support for hatch dialog :(
        drawRelativeZero(painter);
    }
    m_lastPaintEntityPen = RS_Pen();
    drawOverlay(painter);
}

void LC_GraphicViewRenderer::drawRelativeZero(RS_Painter* painter) {
    const RS_Vector relativeZero = m_viewport->getRelativeZero();
    if (!relativeZero.valid || m_relZeroOptions.hideRelativeZero) {
        return;
    }
    m_overlayRelZero.setPos(relativeZero);
    m_overlayRelZero.draw(painter);
}

void LC_GraphicViewRenderer::drawOverlay(RS_Painter* painter) {
    // todo - using inOverlayDrawing flag is ugly, yet needed for proper drawing of containers (like dimensions or texts) that are in overlays
    // while draw for container is performed, the pen is resolved as sub-entities of containers as they are in normal drawing...

    const LC_OverlaysManager* overlaysManager = m_viewport->getOverlaysManager();

    m_inOverlayDrawing = true;

    drawEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::OverlayEffects);
    drawOverlayEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::OverlayEffects);
    drawEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::ActionPreviewEntity);
    drawOverlayEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::ActionPreviewEntity);

    drawEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::PermanentHighlights);
    drawOverlayEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::PermanentHighlights);

    drawEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::Snapper);
    drawOverlayEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::Snapper);
    drawEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::InfoCursor);
    drawOverlayEntitiesInOverlay(overlaysManager, painter, RS2::OverlayGraphics::InfoCursor);

    m_inOverlayDrawing = false;
}

void LC_GraphicViewRenderer::drawEntitiesInOverlay(const LC_OverlaysManager* overlaysManager, RS_Painter* painter,
                                                   const RS2::OverlayGraphics overlayType) {
    const RS_EntityContainer* overlayContainer = overlaysManager->entitiesAt(overlayType);
    if (overlayContainer != nullptr) {
        foreach(auto e, overlayContainer->getEntityList()) {
            const bool selected = e->isSelected();
            // within overlays, we use temporary entities (or clones), so it's safe to modify selection flag there
#ifdef DEBUG_INSERT_PAINT
            if (selected) {
                RS2::EntityType entityType = e->rtti();
                if (entityType == RS2::EntityInsert) {
                    LC_ERR << "Insert";
                }
            }
#endif
            setPenForOverlayEntity(painter, e);
            e->clearSelectionFlag();
            e->draw(painter);
            if (selected) {
                drawEntityReferencePoints(painter, e);
            }
        }
    }
}

void LC_GraphicViewRenderer::drawOverlayEntitiesInOverlay(const LC_OverlaysManager* overlaysManager, RS_Painter* painter,
                                                          const RS2::OverlayGraphics overlayType) {
    LC_OverlayDrawablesContainer* overlayContainer = overlaysManager->drawablesAt(overlayType);
    if (overlayContainer != nullptr) {
        overlayContainer->draw(painter);
        // Drawables set their own pens, bypassing the entity pen cache.
        m_lastPaintEntityPen.setFlag(RS2::FlagInvalid);
    }
}

void LC_GraphicViewRenderer::drawEntityReferencePoints(RS_Painter* painter, const RS_Entity* e) const {
    const RS_VectorSolutions& s = e->getRefPoints();
    const int sz = m_entityHandleHalfSize;
    const size_t refsCount = s.getNumber();
    const size_t lastRef = refsCount - 1;
    constexpr qreal maxValue = std::numeric_limits<qreal>::max();
    auto handleUiPos = QPointF(maxValue, maxValue); // artificial, for drawing first handle
    for (size_t i = 0; i < refsCount; ++i) {
        RS_Color col = m_colorHangle;
        if (i == 0) {
            col = m_colorStartHandle;
        }
        else if (i == lastRef) {
            col = m_colorEndHandleColor;
        }
        painter->drawHandleWCS(s.get(i), col, handleUiPos, sz);
    }
}

void LC_GraphicViewRenderer::drawDraftSign(RS_Painter* painter) const {
    painter->setPen(m_draftSignColor);
    painter->setFont(m_draftSignFont);
    const QSize& size = QFontMetrics(painter->font()).size(Qt::TextSingleLine, m_draftMarkText);

    constexpr int TEXT_LABEL_OFFSET = 5;
    constexpr int TEXT_LABEL_COUNT = 4;

    QRect boundingRect{TEXT_LABEL_OFFSET, TEXT_LABEL_OFFSET, size.width(), size.height()};
    for (int i = 1; i <= TEXT_LABEL_COUNT; ++i) {
        painter->drawText(boundingRect, m_draftMarkText, &boundingRect);
        QPoint position{((i & 1) != 0) ? m_viewport->getWidth() - boundingRect.width() - TEXT_LABEL_OFFSET : TEXT_LABEL_OFFSET,
                        ((i & 2) != 0) ? m_viewport->getHeight() - boundingRect.height() - TEXT_LABEL_OFFSET : TEXT_LABEL_OFFSET};
        boundingRect.moveTopLeft(position);
    }
}

void LC_GraphicViewRenderer::setupRefSnapEntityPen(const RS_Painter* painter, RS_Pen &pen, const LC_RefSnapEntity* const ent, bool inVisualSnap) const {
    if (ent->isStrict()) {
        pen.setLineType(RS2::SolidLine);
    }
    else if (ent->isActive()) {
        pen.setLineType(RS2::DotLineTiny);
    }
    else {
        pen.setLineType(RS2::DotLine2);
    }
    pen.setColor(m_colorVisualSnapGuideEntities); // fixme - cache pen for snap marks in painter!
    if (inVisualSnap) {
        pen.setColor(m_colorVisualSnapDocumentEntities);
        pen.setLineType(RS2::DashLineTiny);
    }
    else {
        pen.setWidth(RS2::LineWidth::Width00);
    }

    const double width = pen.getWidth();
    if (pen.isFullyOpaque()) {
        if (width > 0) {
            // todo - sand - ucs - investigate were it's possible to cache calculated screen width at least during the same render pass.
            // The amount of pens widths is limited - so probably accessing precalculated width will be slightly faster
            double screenWidth = painter->toGuiDX(width * m_unitFactor100 * m_viewportWidthFactor);
            // prevent drawing with 1-width which is slow:
            /* if (RS_Math::round(screenWidth) == 1) {
                 screenWidth = 0.0;
             }
             else*/
            // fixme - not sure about this check. However, without it, lines will stay transparent and then disappear on zooming out. Probably some other threshold value (instead 1) should be used?
            if (screenWidth < 1) {
                screenWidth = 0.0;
            }
            pen.setScreenWidth(screenWidth);
        }
        else {
            pen.setScreenWidth(0.0);
        }
    }
    else {
        // fixme - if we'll support transparency, add necessary processing there
        if (RS_Math::round(pen.getScreenWidth()) == 1) {
            pen.setScreenWidth(0.0);
        }
    }
}

void LC_GraphicViewRenderer::setPenForOverlayEntity(RS_Painter* painter, const RS_Entity* e) {
    // todo - potentially, for overlays (preview etc) we may have simpler processing for pens rather than for normal drawing,
    // todo - therefore, review this later
    const int rtti = e->rtti();
    switch (rtti) {
        case RS2::EntityRefEllipse:
        case RS2::EntityRefPoint:
        case RS2::EntityRefLine:
        case RS2::EntityRefConstructionLine:
        case RS2::EntityRefCircle:
        case RS2::EntityRefArc: {
            // todo - if not ref point are enabled, draw as transparent? Actually, if actions are correct, we should not be there..
            // fixme - cache pen for ref marks in painter!
            RS_Pen pen = e->getPen(true);
            if (e->isHighlighted()) {
                pen.setColor(m_colorPreviewReferenceHighlightedEntities);
            }
            else {
                pen.setColor(m_colorPreviewReferenceEntities);
            }
            pen.setLineType(RS2::SolidLine);
            pen.setWidth(RS2::LineWidth::Width00);

            // todo - sand - ucs -  USE THE SAME CACHING OF THE PEN!!!! The amount of overlay entities should be small, yet still...
            e->setPen(pen);
            painter->setPen(pen);
            break;
        }
        case RS2::EntitySnapMark: {
            RS_Pen pen;
            // fixme - cache pen for snap marks in painter!
            auto snapMark = static_cast<const LC_RefSnapMark*>(e);
            pen.setColor(snapMark->getMarkType() == LC_RefSnapMark::PROJECTED ? m_colorVisualSnapProjectedSnap : m_colorVisualSnapVertexes);
            pen.setLineType(RS2::SolidLine);
            pen.setWidth(RS2::LineWidth::Width00);
            painter->setPen(pen);
            break;
        }
        case RS2::EntitySnapConstructionLine: {
            RS_Pen pen;
            pen.setColor(m_colorVisualSnapGuideEntities); // fixme - cache pen for snap marks in painter!
            const auto ent = static_cast<const LC_RefSnapConstructionLine*>(e);
            setupRefSnapEntityPen(painter, pen, ent, e->getFlag(RS2::FlagInVisualSnap));
            painter->setPen(pen, RS_Painter::DashSpace::Screen);
            break;
        }
        case RS2::EntitySnapCircle: {
            RS_Pen pen;
            pen.setColor(m_colorVisualSnapGuideEntities); // fixme - cache pen for snap marks in painter!
            const auto ent = static_cast<const LC_RefSnapCircle*>(e);
            setupRefSnapEntityPen(painter, pen, ent, e->getFlag(RS2::FlagInVisualSnap));
            painter->setPen(pen, RS_Painter::DashSpace::Screen);
            break;
        }
        case RS2::EntitySnapArc: {
            RS_Pen pen;
            pen.setColor(m_colorVisualSnapGuideEntities); // fixme - cache pen for snap marks in painter!
            const auto ent = static_cast<const LC_RefSnapCircle*>(e);
            setupRefSnapEntityPen(painter, pen, ent, e->getFlag(RS2::FlagInVisualSnap));
            painter->setPen(pen, RS_Painter::DashSpace::Screen);
            break;
        }
        case RS2::EntitySnapLine:{

            RS_Pen pen = e->getPen(true);
            const auto ent = static_cast<const LC_RefSnapLine*>(e);
            setupRefSnapEntityPen(painter, pen, ent, e->getFlag(RS2::FlagInVisualSnap));
            painter->setPen(pen, RS_Painter::DashSpace::Screen);
            break;
        }
        default: {
            if (m_draftMode) {
                if (m_ignoreDraftForHighlight) {
                    setPenForEntity(painter, e, true);
                }
                else {
                    setPenForDraftEntity(painter, e, true);
                }
            }
            else {
                if (m_scaleLineWidth) {
                    setPenForEntity(painter, e, true);
                }
                else {
                    setPenForDraftEntity(painter, e, true);
                }
            }
            return;
        }
    }
    // The pen above bypassed the entity pen cache.
    m_lastPaintEntityPen.setFlag(RS2::FlagInvalid);
}

void LC_GraphicViewRenderer::setPenForEntity(RS_Painter* painter, const RS_Entity* e, const bool inOverlay) {
#ifdef DEBUG_RENDERING
    getPenTimer.start();
#endif
    // Getting pen from entity (or layer)
    RS_Pen pen = e->getPenResolved();
#ifdef DEBUG_RENDERING
    getPenTime += getPenTimer.nsecsElapsed();
#endif
    const bool highlighted = e->getFlag(RS2::FlagHighlighted);
    const bool selected = e->getFlag(RS2::FlagSelected);
    const bool overlayPaint = inOverlay || m_inOverlayDrawing;
    const bool inVisualSnap = e->getFlag(RS2::FlagInVisualSnap);
    // try to avoid pen setup if the pen and entity flags are the same as for previous entity. This is important for performance reasons, so we'll reuse
    // painter pen set previously. This check assumed that that all previous entity drawing were performed via this function and no
    // arbitrary QPainter::setPen was called between drawing entities.
    constexpr auto dashSpace = RS_Painter::DashSpace::Model;
    const double patternOffset = painter->currentDashOffset(dashSpace);
    // fixme - replace several booleans by Flags value
    if (!m_lastPaintedDraft && m_lastPaintedHighlighted == highlighted && m_lastPaintedSelected == selected && m_lastPaintOverlay == overlayPaint && m_lastPenInVisualSnap == inVisualSnap) {
        // A named and an unnamed pen of one enum may draw different dashes.
        if (m_lastPaintEntityPen.isSameAs(pen, patternOffset, m_lastPaintedPattern) &&
            m_lastPaintEntityPen.hasLineTypeName() == pen.hasLineTypeName()) {
            return;
        }
    }
    else {
        m_lastPaintedDraft = false;
        m_lastPaintedHighlighted = highlighted;
        m_lastPaintedSelected = selected;
        m_lastPaintOverlay = overlayPaint;
        m_lastPenInVisualSnap = inVisualSnap;
    }
    m_lastPaintEntityPen.updateBy(pen);
    m_lastPaintEntityPen.setDashOffset(patternOffset);

#ifdef DEBUG_RENDERING
    setPenTimer.start();
#endif
    // Avoid negative widths
    //    int w = std::max(static_cast<int>(pen.getWidth()), 0);
    const double width = pen.getWidth();
    if (pen.isFullyOpaque()) {
        if (width > 0) {
            // todo - sand - ucs - investigate were it's possible to cache calculated screen width at least during the same render pass.
            // The amount of pens widths is limited - so probably accessing precalculated width will be slightly faster
            double screenWidth = painter->toGuiDX(width * m_unitFactor100 * m_viewportWidthFactor);
            // prevent drawing with 1-width which is slow:
            /* if (RS_Math::round(screenWidth) == 1) {
                 screenWidth = 0.0;
             }
             else*/
            // fixme - not sure about this check. However, without it, lines will stay transparent and then disappear on zooming out. Probably some other threshold value (instead 1) should be used?
            if (screenWidth < 1) {
                screenWidth = 0.0;
            }
            pen.setScreenWidth(screenWidth);
        }
        else {
            pen.setScreenWidth(0.0);
        }
    }
    else {
        // fixme - if we'll support transparency, add necessary processing there
        if (RS_Math::round(pen.getScreenWidth()) == 1) {
            pen.setScreenWidth(0.0);
        }
    }

    if (overlayPaint) {
        // fixme - sand - ucs - rethink style for overlay entity!!
        if (highlighted) {
            // Glowing effects on mouse hovering: use the "selected" color
            // for glowing effects on mouse hovering, draw solid lines
            // ALCOCAD: come AutoCAD, al passaggio l'oggetto tiene il suo colore e si ispessisce.
            if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast)
                || pen.getColor().colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance) {
                pen.setColor(m_colorForeground);
            }
            pen.setScreenWidth(std::max(pen.getScreenWidth(), 1.0) + 2.0);
        }
        else if (inVisualSnap) {
            pen.setColor(m_colorVisualSnapDocumentEntities);
            pen.setLineType(RS2::SolidLine);
        }
        else {
            if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast) || (pen.getColor().toIntColor() == RS_Color::Black)
                // fixme - sand - think about Black... is it really necessary there?
                || (pen.getColor().colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance)) {
                pen.setColor(m_colorForeground);
            }
        }
    }
    else {
        // this entity is selected:
        if (selected) {
            pen = selectedPen(pen, e);
        }
        // this entity is highlighted:
        else if (highlighted) {
            pen.setColor(m_colorVisualSnapDocumentEntities);
            pen.setLineType(RS2::SolidLine);
        }
        else if (inVisualSnap) {
            pen.setColor(m_colorHighlightedEntity);
        }
        else if (e->getFlag(RS2::FlagTransparent)) {
            pen.setColor(m_colorBackground);
        }
        else if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast) || (pen.getColor().toIntColor() == RS_Color::Black
            // fixme - sand - think about Black... is it really necessary there?
            && pen.getColor().colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance)) {
            pen.setColor(m_colorForeground);
        }
    }

    pen.setDashOffset(patternOffset);

    // deleting not drawing:

    // LC_ERR << "PEN " << pen.getColor().name() << "Width: " << pen.getWidth() <<  " | " << pen.getScreenWidth() << " LT " << pen.getLineType();
#ifdef DEBUG_RENDERING
    setPenTime += setPenTimer.nsecsElapsed(); painterSetPenTimer.start();
#endif
    painter->setPen(pen, dashSpace);
#ifdef DEBUG_RENDERING
    painterSetPenTime += painterSetPenTimer.nsecsElapsed();

#endif
    m_lastPaintedPattern = painter->penHasDashPattern();
}

void LC_GraphicViewRenderer::setPenForDraftEntity(RS_Painter* painter, const RS_Entity* e, const bool inOverlay) {
#ifdef DEBUG_RENDERING
    setPenTimer.start();
#endif
    RS_Pen pen = e->getPenResolved();
    const bool highlighted = e->getFlag(RS2::FlagHighlighted);
    const bool selected = e->getFlag(RS2::FlagSelected);
    const bool overlayPaint = inOverlay || m_inOverlayDrawing;
    const bool inVisualSnap = e->getFlag(RS2::FlagInVisualSnap);
    // try to avoid pen setup if the pen and entity flags are the same as for previous entity. This is important for performance reasons, so we'll reuse
    // painter pen set previously. This check assumed that that all previous entity drawing were performed via this function and no
    // arbitrary QPainter::setPen was called between drawing entities.
    constexpr auto dashSpace = RS_Painter::DashSpace::Model;
    const double patternOffset = painter->currentDashOffset(dashSpace);
    if (m_lastPaintedDraft && m_lastPaintedHighlighted == highlighted && m_lastPaintedSelected == selected && m_lastPaintOverlay == overlayPaint && m_lastPenInVisualSnap == inVisualSnap) {
        // A named and an unnamed pen of one enum may draw different dashes.
        if (m_lastPaintEntityPen.isSameAs(pen, patternOffset, m_lastPaintedPattern) &&
            m_lastPaintEntityPen.hasLineTypeName() == pen.hasLineTypeName()) {
            return;
        }
    }
    else {
        m_lastPaintedDraft = true;
        m_lastPaintedHighlighted = highlighted;
        m_lastPaintedSelected = selected;
        m_lastPaintOverlay = overlayPaint;
        m_lastPenInVisualSnap = inVisualSnap;
    }
    m_lastPaintEntityPen.updateBy(pen);
    m_lastPaintEntityPen.setDashOffset(patternOffset);
    pen.setScreenWidth(0.0);

    if (overlayPaint) {
        if (highlighted) {
            // Glowing effects on mouse hovering: use the "selected" color
            // for glowing effects on mouse hovering, draw solid lines
            // ALCOCAD: come AutoCAD, al passaggio l'oggetto tiene il suo colore e si ispessisce.
            if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast)
                || pen.getColor().colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance) {
                pen.setColor(m_colorForeground);
            }
            pen.setScreenWidth(std::max(pen.getScreenWidth(), 1.0) + 2.0);
        }
        else if (inVisualSnap) {
            pen.setColor(m_colorVisualSnapDocumentEntities);
        }
        else {
            if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast)
                || (pen.getColor().toIntColor() == RS_Color::Black && pen.getColor().
                colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance)) {
                pen.setColor(m_colorForeground);
            }
        }
    }
    else {
        // this entity is selected:
        if (selected) {
            pen = selectedPen(pen, e);
        }
        else if (highlighted) {
            pen.setColor(m_colorHighlightedEntity);
        }
        else if (inVisualSnap) {
            pen.setColor(m_colorVisualSnapDocumentEntities);
        }
        else if (e->getFlag(RS2::FlagTransparent)) {
            pen.setColor(m_colorBackground);
        }
        else if (pen.getColor().isEqualIgnoringFlags(m_colorBackgroundForContrast)
                 || (pen.getColor().toIntColor() == RS_Color::Black && pen.getColor()
           .colorDistance(m_colorBackgroundForContrast) < RS_Color::MinColorDistance)) {
            pen.setColor(m_colorForeground);
        }
    }

    pen.setDashOffset(patternOffset);

    // LC_ERR << "PEN " << pen.getColor().name() << "Width: " << pen.getWidth() <<  " | " << pen.getScreenWidth() << " LT " << pen.getLineType();
    painter->setPen(pen, dashSpace);
#ifdef DEBUG_RENDERING
    setPenTime += setPenTimer.nsecsElapsed();
#endif
    m_lastPaintedPattern = painter->penHasDashPattern();
}

/**
 * This virtual method can be overwritten to draw the absolute
 * zero. It's called from within drawIt(). The default implementation
 * draws a simple red cross on the zero of the sheet
 * This function can ONLY be called from within a paintEvent because it will
 * use the painter
 *
 * @see drawIt()
 */
void LC_GraphicViewRenderer::drawCoordinateSystems(RS_Painter* painter) {
    double originPointX = m_viewport->toGuiX(0.0);
    double originPointY = m_viewport->toGuiY(0.0);
    if (m_ucsMarkOptions.hideIcon) {
        return;
    }
    if (!qEnvironmentVariableIsSet("ALCOCAD_OLD_UCSICON")) {
        // ALCOCAD: icona UCS come AutoCAD (UCSICON "Origine"): sull'origine se
        // visibile, altrimenti nell'angolo in basso a sinistra; nessuna croce.
        const int margin = 34;
        const RS_Graphic* shown = m_viewport->getGraphic();
        if (shown != nullptr && shown->shownLayoutHandle() != 0) {
            // Nello spazio carta AutoCAD mostra la squadra blu nell'angolo.
            const double x = 18.0, y = m_viewport->getHeight() - 18.0;
            RS_Pen blue(RS_Color(60, 90, 235), RS2::Width00, RS2::SolidLine);
            blue.setScreenWidth(1);
            painter->setPen(blue);
            const auto seg = [painter](const double x1, const double y1, const double x2, const double y2) {
                painter->drawLineUISimple(RS_Vector(x1, y1), RS_Vector(x2, y2));
            };
            seg(x, y, x, y - 88.0);
            seg(x, y - 88.0, x + 50.0, y);
            seg(x + 50.0, y, x, y);
            seg(x, y - 8.0, x + 8.0, y - 8.0);
            seg(x + 8.0, y - 8.0, x + 8.0, y);
            seg(x + 28.0, y - 14.0, x + 38.0, y - 4.0);
            seg(x + 28.0, y - 4.0, x + 38.0, y - 14.0);
            seg(x + 3.0, y - 64.0, x + 8.0, y - 58.0);
            seg(x + 13.0, y - 64.0, x + 8.0, y - 58.0);
            seg(x + 8.0, y - 58.0, x + 8.0, y - 52.0);
            return;
        }
        // Dentro una finestra di layout l'icona sta nel suo angolo.
        const bool floating = shown != nullptr && shown->floatingViewport() != nullptr;
        const double left = floating ? m_viewport->getBorderLeft() - 20 : 0;
        const double bottom = m_viewport->getHeight() - (floating ? m_viewport->getBorderBottom() - 20 : 0);
        const double right = m_viewport->getWidth() - (floating ? m_viewport->getBorderRight() : 0);
        const double top = floating ? m_viewport->getBorderTop() : 0;
        const bool visible = originPointX >= left + margin && originPointX <= right - margin &&
                             originPointY >= top + margin && originPointY <= bottom - margin;
        const RS_Vector o = visible ? RS_Vector(originPointX, originPointY)
                                    : RS_Vector(left + margin, bottom - margin);
        const double len = 42.0;
        // Come AutoCAD LT 2027: tratto sottile, colore dell'interfaccia in
        // contrasto con lo sfondo, nessuna freccia, quadratino sull'origine.
        const RS_Color bg = getBackgroundColor();
        const bool dark = !floating && 0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue() < 128.0;
        RS_Pen pen(dark ? RS_Color(214, 217, 221) : RS_Color(40, 40, 40), RS2::Width00, RS2::SolidLine);
        pen.setScreenWidth(1);
        painter->setPen(pen);
        const double b = 4.0;
        painter->drawLineUISimple(RS_Vector(o.x + b, o.y), RS_Vector(o.x + len, o.y));
        painter->drawLineUISimple(RS_Vector(o.x, o.y - b), RS_Vector(o.x, o.y - len));
        painter->drawLineUISimple(RS_Vector(o.x - b, o.y - b), RS_Vector(o.x + b, o.y - b));
        painter->drawLineUISimple(RS_Vector(o.x + b, o.y - b), RS_Vector(o.x + b, o.y + b));
        painter->drawLineUISimple(RS_Vector(o.x + b, o.y + b), RS_Vector(o.x - b, o.y + b));
        painter->drawLineUISimple(RS_Vector(o.x - b, o.y + b), RS_Vector(o.x - b, o.y - b));
        // X e Y tracciate a mano come le lettere dell'icona di AutoCAD.
        const double x0 = o.x + len + 3.0, y0 = o.y - 11.0, g = 9.0;
        painter->drawLineUISimple(RS_Vector(x0, y0), RS_Vector(x0 + g, y0 + g));
        painter->drawLineUISimple(RS_Vector(x0, y0 + g), RS_Vector(x0 + g, y0));
        const double yx = o.x + 7.0, yy = o.y - len - 13.0;
        painter->drawLineUISimple(RS_Vector(yx - 4.5, yy), RS_Vector(yx, yy + 5.0));
        painter->drawLineUISimple(RS_Vector(yx + 4.5, yy), RS_Vector(yx, yy + 5.0));
        painter->drawLineUISimple(RS_Vector(yx, yy + 5.0), RS_Vector(yx, yy + 10.0));
        return;
    }
    if (!m_absZeroOptions.extendAxisLines) {
        //ucs absolute zero, x and y axis
        m_overlayAbsZero.updateOrigin(originPointX, originPointY);
        m_overlayAbsZero.draw(painter);
    }

    // origin of UCS coordinates marker (0.0 in UCS)
    if (m_ucsMarkOptions.showUcsZeroMarker) {
        m_overlayUCSMark.update({originPointX, originPointY}, 0, false);
        m_overlayUCSMark.draw(painter);
    }

    // origin of WCS
    if (m_viewport->hasUCS() && m_ucsMarkOptions.showWcsZeroMarker) {
        double uiWCSOriginX, uiWCSOriginY;
        painter->toGui(RS_Vector(0, 0), uiWCSOriginX, uiWCSOriginY);
        const double wcsXAxisAngleInUCS = -m_viewport->getXAxisAngle();
        m_overlayUCSMark.update({uiWCSOriginX, uiWCSOriginY}, wcsXAxisAngleInUCS, true);
        m_overlayUCSMark.draw(painter);
    }

    if (m_anglesBaseOptions.showAnglesBaseMark) {
        bool showByPolicy = true;
        const double baseAngle = m_angleBasisBaseAngle;
        const bool counterClockWise = m_angleBasisCounterClockwise;
        if (m_anglesBaseOptions.displayPolicy != LC_AnglesBaseMarkOptions::SHOW_ALWAYS) {
            showByPolicy = LC_LineMath::isMeaningfulAngle(baseAngle) || !counterClockWise;
        }
        if (showByPolicy) {
            m_overlayAnglesBaseMark.update({originPointX, originPointY}, baseAngle, counterClockWise);
            m_overlayAnglesBaseMark.draw(painter);
        }
    }
}

void LC_GraphicViewRenderer::doSetupBeforeContainerDraw() {
    LC_WidgetViewPortRenderer::doSetupBeforeContainerDraw();
    m_lastPaintedHighlighted = false;
    m_lastPaintedSelected = false;
    m_lastPaintOverlay = false;
    m_lastPaintedDraft = false;
}
