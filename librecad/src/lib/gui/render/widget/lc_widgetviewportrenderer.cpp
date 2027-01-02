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
#include "lc_widgetviewportrenderer.h"

#include "lc_graphicviewport.h"
#include "rs_document.h"
#include "rs_graphic.h"
#include "lc_paperspace.h"
#include "lc_viewportentity.h"
#include <QColor>
#include <QRectF>
#include <QBrush>
#include <QPainter>
#include <QPen>
#include "rs_layer.h"
#include "rs_entitycontainer.h"
#include "rs_math.h"
#include "rs_painter.h"
#include "rs_settings.h"

LC_WidgetViewPortRenderer::LC_WidgetViewPortRenderer(LC_GraphicViewport *viewport, QPaintDevice* paintDevice):
    LC_GraphicViewportRenderer(viewport, paintDevice)
    , m_pixmapLayerBackground{ std::make_unique<QPixmap>() }
    , m_pixmapLayerDrawing{ std::make_unique<QPixmap>() }
    , m_pixmapLayerOverlays{ std::make_unique<QPixmap>() }
    , m_pixmapLayer1{ std::make_unique<QPixmap>(1,1) }
{
}

LC_WidgetViewPortRenderer::~LC_WidgetViewPortRenderer() = default;


void LC_WidgetViewPortRenderer::loadSettings() {
    LC_GraphicViewportRenderer::loadSettings();
    LC_GROUP("Appearance");
    {
        m_antialiasing  = LC_GET_BOOL("Antialiasing");
        m_classicRenderer =  LC_GET_BOOL("ClassicRenderer", true);
    }

    LC_GROUP("Render");
    {
        m_render_minRenderableTextHeightInPx = LC_GET_INT("MinRenderableTextHeightPx", 4);
        const int minArcRadius100 = LC_GET_INT("MinArcRadius", 80);
        m_render_minArcDrawingRadius = minArcRadius100 / 100.0;

        const int minCircleRadius100 = LC_GET_INT("MinCircleRadius", 200);
        m_render_minCircleDrawingRadius = minCircleRadius100 / 100.0;

        const int minLineLen100 = LC_GET_INT("MinLineLen", 200);
        m_render_minLineDrawingLen = minLineLen100 / 100.0;

        const int minEllipseMajor100 = LC_GET_INT("MinEllipseMajor", 200);
        m_render_minEllipseMajorRadius = minEllipseMajor100 / 100.0;

        const int minEllipseMinor100 = LC_GET_INT("MinEllipseMinor", 200);
        m_render_minEllipseMinorRadius = minEllipseMinor100 / 100.0;

        m_render_arcsInterpolate = LC_GET_BOOL("ArcRenderInterpolate", false);

        m_render_arcsInterpolateAngleFixed = LC_GET_BOOL("ArcRenderInterpolateSegmentFixed", true);

        const int angle100 = LC_GET_INT("ArcRenderInterpolateSegmentAngle", 500);
        m_render_arcsInterpolateAngleValue = RS_Math::deg2rad(angle100 / 100.0);

        const int sagittaMax = LC_GET_INT("ArcRenderInterpolateSegmentSagitta",90);
        m_render_arcsInterpolateMaxSagitta = sagittaMax / 100.0;

        m_render_circlesSameAsArcs = LC_GET_BOOL("CircleRenderAsArcs", false);
    } // Render group
    LC_GROUP_END();
}

void LC_WidgetViewPortRenderer::doRender() {

#ifdef DEBUG_RENDERING
    QElapsedTimer timer;
    timer.start();
    drawEntityCount = 0;
    entityDrawTime = 0;
    isVisibleTime = 0;
    isConstructionTime  = 0;
    setPenTime = 0;
    painterSetPenTime = 0;
    getPenTime = 0;


    drawLayerBackgroundTime = 0;
    drawLayerEntitiesTime = 0;
    drawLayerOverlaysTime = 0;
#endif
    if (m_antialiasing){
        if (m_classicRenderer) {
            paintClassicalBuffered(m_paintDevice);
        }
        else{
            paintSequental(m_paintDevice);
        }
    }
    else{
        paintClassicalBuffered(m_paintDevice);
    }

#ifdef DEBUG_RENDERING
    LC_ERR<<"Paint:"  << timer.elapsed() <<
    " Layer 1 - Background: "  << drawLayerBackgroundTime <<" Layer 2 - Entities:"  << drawLayerEntitiesTime  <<" Layer 3 - overlays: "  << drawLayerOverlaysTime
    << " Entity Draw: " << entityDrawTime*1e-6 <<  " isVisible: " << isVisibleTime*1e-6 <<  " isConstruction: " << isConstructionTime*1e-6
    << " setPen: " << setPenTime*1e-6 <<  " getPen: " << getPenTime*1e-6 << " painter setPen: " << painterSetPenTime*1e-6 << " Entities: " << drawEntityCount;
#endif

    m_redrawMethod=RS2::RedrawNone;
}

void LC_WidgetViewPortRenderer::paintSequental(QPaintDevice* pd) {
    // width/height are in logical pixels; on HiDPI displays the physical pixel
    // count is larger by the device pixel ratio (e.g. 1.5x on a 150% scaled desktop).
    const int width = m_viewport->getWidth();
    const int height = m_viewport->getHeight();
    const qreal devicePixelRatio = pd->devicePixelRatioF();
    // Allocate pixmaps at physical resolution so the GPU has real pixels to fill,
    // not a upscaled logical-resolution buffer that Qt would stretch to fit.
    const int physicalWidth = qRound(width * devicePixelRatio);
    const int physicalHeight = qRound(height * devicePixelRatio);

    // QPixmap::size() returns the physical pixel size after setDevicePixelRatioF(),
    // so compare against physical dimensions to detect actual resize events.
    const QSize s0(physicalWidth, physicalHeight);
    if (m_pixmapLayerBackground->size() != s0){
        // Tell Qt the logical-to-physical mapping so drawPixmap() onto pd places
        // the content at the correct logical coordinates without blurry upscaling.
        m_pixmapLayerBackground = std::make_unique<QPixmap>(physicalWidth, physicalHeight);
        m_pixmapLayerBackground->setDevicePixelRatio(devicePixelRatio);
        m_pixmapLayerDrawing = std::make_unique<QPixmap>(physicalWidth, physicalHeight);
        m_pixmapLayerDrawing->setDevicePixelRatio(devicePixelRatio);
        m_pixmapLayerOverlays = std::make_unique<QPixmap>(physicalWidth, physicalHeight);
        m_pixmapLayerOverlays->setDevicePixelRatio(devicePixelRatio);
        m_redrawMethod=static_cast<RS2::RedrawMethod>(m_redrawMethod | RS2::RedrawGrid);
    }

    if ((m_redrawMethod & RS2::RedrawGrid) != 0) {
        m_pixmapLayerBackground->fill(m_colorBackground);
        RS_Painter painterBackground(m_pixmapLayerBackground.get());
        setupPainter(&painterBackground);
        drawLayerBackground(&painterBackground);
        painterBackground.end();
        m_redrawMethod=static_cast<RS2::RedrawMethod>(m_redrawMethod | RS2::RedrawDrawing);
    }

    if ((m_redrawMethod & RS2::RedrawDrawing) != 0) {
        // DRaw layer 2
        *m_pixmapLayerDrawing = *m_pixmapLayerBackground;
        RS_Painter painterLayerDrawing(m_pixmapLayerDrawing.get());
        setupPainter(&painterLayerDrawing);

        drawLayerEntities(&painterLayerDrawing);
        drawLayerEntitiesOver(&painterLayerDrawing);
        painterLayerDrawing.end();
        m_redrawMethod=static_cast<RS2::RedrawMethod>(m_redrawMethod | RS2::RedrawOverlay);
    }

    if ((m_redrawMethod & RS2::RedrawOverlay) != 0) {
        *m_pixmapLayerOverlays = *m_pixmapLayerDrawing;
        RS_Painter painterLayerOverlays(m_pixmapLayerOverlays.get());
        setupPainter(&painterLayerOverlays);

        painterLayerOverlays.setRenderHint(QPainter::Antialiasing);
        drawLayerOverlays(&painterLayerOverlays);
    }

    RS_Painter wPainter(pd);
    wPainter.drawPixmap(0, 0, *m_pixmapLayerOverlays);
}


void LC_WidgetViewPortRenderer::paintClassicalBuffered(QPaintDevice* pd) {
    // See paintSequental for the HiDPI rationale: pixmaps must be allocated at
    // physical resolution and marked with the device pixel ratio so Qt maps
    // logical coordinates to real pixels without blurry upscaling.
    const int width = m_viewport->getWidth();
    const int height = m_viewport->getHeight();
    const qreal devicePixelRatio = pd->devicePixelRatioF();
    const int physicalWidth = qRound(width * devicePixelRatio);
    const int physicalHeight = qRound(height * devicePixelRatio);
    const QSize s0(physicalWidth, physicalHeight);
    const bool sizeDifferent = m_pixmapLayer1->size() != s0;
    if (sizeDifferent){
        m_pixmapLayer1 = std::make_unique<QPixmap>(physicalWidth, physicalHeight);
        m_pixmapLayer1->setDevicePixelRatio(devicePixelRatio);
        m_pixmapLayer2 = std::make_unique<QPixmap>(physicalWidth, physicalHeight);
        m_pixmapLayer2->setDevicePixelRatio(devicePixelRatio);
        m_pixmapLayer3 = std::make_unique<QPixmap>(physicalWidth, physicalHeight);
        m_pixmapLayer3->setDevicePixelRatio(devicePixelRatio);
        m_redrawMethod = RS2::RedrawAll;
    }

    // Draw Layer 1
    if ((m_redrawMethod & RS2::RedrawGrid) != 0) {
        m_pixmapLayer1->fill(m_colorBackground);
        RS_Painter painterBackground(m_pixmapLayer1.get());
        setupPainter(&painterBackground);
        drawLayerBackground(&painterBackground);
    }

    if ((m_redrawMethod & RS2::RedrawDrawing) != 0) {
        // DRaw layer 2
        m_pixmapLayer2->fill(Qt::transparent);
        RS_Painter painterLayerDrawing(m_pixmapLayer2.get());
        setupPainter(&painterLayerDrawing);
        drawLayerEntities(&painterLayerDrawing);
        drawLayerEntitiesOver(&painterLayerDrawing);
    }

    if ((m_redrawMethod & RS2::RedrawOverlay) != 0) {
        m_pixmapLayer3->fill(Qt::transparent);
        RS_Painter painter3(m_pixmapLayer3.get());
        setupPainter(&painter3);
        drawLayerOverlays( &painter3);
    }

    // Finally paint the layers back on the screen, bitblk to the rescue!
    RS_Painter wPainter(pd);
    wPainter.drawPixmap(0, 0, *m_pixmapLayer1);
    wPainter.drawPixmap(0, 0, *m_pixmapLayer2);
    wPainter.drawPixmap(0, 0, *m_pixmapLayer3);
}

void LC_WidgetViewPortRenderer::setupPainter(RS_Painter *painter) {
    LC_GraphicViewportRenderer::setupPainter(painter);
    painter->setMinCircleDrawingRadius(m_render_minCircleDrawingRadius);
    painter->setMinArcDrawingRadius(m_render_minArcDrawingRadius);
    painter->setMinLineDrawingLen(m_render_minLineDrawingLen);
    painter->setMinEllipseMajorRadius(m_render_minEllipseMajorRadius);
    painter->setMinEllipseMinorRadius(m_render_minEllipseMinorRadius);
    painter->setPenCapStyle(m_penCapStyle);
    painter->setPenJoinStyle(m_penJoinStyle);
    painter->setMinRenderableTextHeightInPx(m_render_minRenderableTextHeightInPx);

    painter->setRenderArcsInterpolate(m_render_arcsInterpolate);
    painter->setRenderArcsInterpolationAngleFixed(m_render_arcsInterpolateAngleFixed);
    painter->setRenderArcsInterpolationAngleValue(m_render_arcsInterpolateAngleValue);
    painter->setRenderArcsInterpolationMaxSagitta(m_render_arcsInterpolateMaxSagitta);
    painter->setRenderCirclesSameAsArcs(m_render_circlesSameAsArcs);

    if (m_antialiasing) {
        painter->setRenderHint(QPainter::Antialiasing);
    }
}


void LC_WidgetViewPortRenderer::drawLayerBackground(RS_Painter *painter) {
#ifdef DEBUG_RENDERING_DETAILS
    drawLayerBackgroundTimer.start();
#endif
    doDrawLayerBackground(painter);
#ifdef DEBUG_RENDERING_DETAILS
    drawLayerBackgroundTime += drawLayerBackgroundTimer.elapsed();
#endif
}


// fixme - sand - ADD additional pass with ordering of entities - in order to draw construction entities under normal ones!!!

void LC_WidgetViewPortRenderer::drawLayerEntities(RS_Painter* painter) {
#ifdef DEBUG_RENDERING_DETAILS
    drawLayerEntitiesTimer.start();
#endif

    RS_Document *document = m_viewport->getDocument();
    // ALCOCAD: in un layout il disegno contiene lo spazio carta; sotto vanno
    // il foglio e le finestre sul modello.
    const RS_Color savedBackground = m_colorBackground;
    const RS_Color savedContrast = m_colorBackgroundForContrast;
    bool inLayout = false;
    QRectF activeFrame;
    QList<RS_Layer*> hidden;
    // Sul foglio un'unita' e' un millimetro, qualunque sia l'unita' del modello.
    const double savedUnit = m_unitFactor100;
    if (RS_Graphic* graphic = m_viewport->getGraphic(); graphic != nullptr) {
        if (LC_PaperSpace* paper = graphic->shownPaperSpace(); paper != nullptr) {
            m_unitFactor100 = 0.01;
            drawPaperSpaceLayout(painter, graphic, paper);
            setBackground(RS_Color(255, 255, 255));
            inLayout = true;
        }
        else if (const LC_ViewportEntity* active = graphic->floatingViewport(); active != nullptr) {
            paper = graphic->paperSpaceOfLayout(graphic->floatingLayoutHandle());
            const LC_PaperViewport& vp = active->data();
            const double scale = vp.scale();
            if (paper != nullptr && scale > 0.0) {
                // Si lavora sul modello dentro una finestra: attorno si vede il foglio.
                RS_Vector center = vp.viewCenter;
                if (vp.source != nullptr) center += RS_Vector(vp.source->viewTarget.x, vp.source->viewTarget.y);
                const double ox = m_viewport->offsetXExact(), oy = m_viewport->offsetYExact(), f = m_viewport->getFactor().x;
                const double paperFactor = f / scale;
                const LC_Rect modelRect = m_renderBoundingClipRect;
                m_unitFactor100 = 0.01;
                m_viewport->justSetOffsetAndFactor(ox - (vp.center.x - center.x * scale) * paperFactor,
                                                   oy - (vp.center.y - center.y * scale) * paperFactor, paperFactor);
                painter->setViewPort(m_viewport);
                m_renderBoundingClipRect = prepareBoundingClipRect();
                drawPaperSpaceLayout(painter, graphic, paper);
                setBackground(RS_Color(255, 255, 255));
                painter->setDrawSelectedOnly(false);
                doSetupBeforeContainerDraw();
                justDrawEntity(painter, paper->entities());
                double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
                m_viewport->toUI(vp.paperMin(), x1, y1);
                m_viewport->toUI(vp.paperMax(), x2, y2);
                activeFrame = QRectF(QPointF(x1, y1), QPointF(x2, y2)).normalized();
                m_viewport->justSetOffsetAndFactor(ox, oy, f);
                painter->setViewPort(m_viewport);
                m_renderBoundingClipRect = modelRect;
                painter->QPainter::save();
                painter->QPainter::setClipRect(activeFrame, Qt::IntersectClip);
                hidden = freezeViewportLayers(graphic, active);
                m_viewportWidthFactor = 1.0 / scale;
                inLayout = true;
            }
        }
    }
    painter->setDrawSelectedOnly(false);
    doSetupBeforeContainerDraw();
    justDrawEntity(painter, document);

    QList<RS_Entity*> selectedEntities;
    if (document->collectSelected(selectedEntities)) {
        painter->setDrawSelectedOnly(true);
        doSetupBeforeContainerDraw();
        for (const auto e: std::as_const(selectedEntities)) {
            painter->drawEntity(e);
        }
    }
    for (RS_Layer* layer : std::as_const(hidden)) {
        layer->freeze(false);
    }
    m_unitFactor100 = savedUnit;
    m_viewportWidthFactor = 1.0;
    if (!activeFrame.isNull()) {
        // Come in AutoCAD la finestra attiva ha il bordo spesso.
        painter->QPainter::restore();
        painter->QPainter::save();
        painter->QPainter::setPen(QPen(Qt::black, 3.0));
        painter->QPainter::setBrush(Qt::NoBrush);
        painter->QPainter::drawRect(activeFrame);
        painter->QPainter::restore();
    }
    if (inLayout) {
        setBackground(savedBackground, savedContrast);
    }

#ifdef DEBUG_RENDERING_DETAILS
    drawLayerEntitiesTime += drawLayerEntitiesTimer.elapsed();
#endif
}

void LC_WidgetViewPortRenderer::doSetupBeforeContainerDraw() {
    m_lastPaintEntityPen = RS_Pen{};
    m_lastPaintEntityPen.setFlags(RS2::FlagInvalid);
}


void LC_WidgetViewPortRenderer::drawLayerOverlays(RS_Painter *painter) {
#ifdef DEBUG_RENDERING_DETAILS
    drawLayerOverlaysTimer.start();
#endif
    doDrawLayerOverlays(painter);
#ifdef DEBUG_RENDERING_DETAILS
    drawLayerOverlaysTime +=  drawLayerOverlaysTimer.elapsed();
#endif
}

// ALCOCAD ---------------------------------------------------------------------
// Layout: foglio bianco su fondo grigio, finestre che mostrano il modello in
// scala (ritagliate sul loro contorno) e sopra le entità dello spazio carta.
void LC_WidgetViewPortRenderer::drawPaperSpaceLayout(RS_Painter* painter, RS_Graphic* graphic, LC_PaperSpace* paper) {
    RS_Vector sheetMin;
    RS_Vector sheetMax;
    graphic->layoutSheetExtents(graphic->displayedLayoutHandle(), sheetMin, sheetMax);

    const int width = m_viewport->getWidth();
    const int height = m_viewport->getHeight();
    QPainter* qpainter = painter;
    qpainter->fillRect(QRectF(0, 0, width, height), QBrush(QColor(0x5d, 0x61, 0x67)));

    double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
    m_viewport->toUI(sheetMin, x1, y1);
    m_viewport->toUI(sheetMax, x2, y2);
    const QRectF sheet = QRectF(QPointF(x1, y1), QPointF(x2, y2)).normalized();
    qpainter->fillRect(sheet.translated(5, 5), QBrush(QColor(0, 0, 0, 110)));
    qpainter->fillRect(sheet, QBrush(Qt::white));

    // Sul foglio bianco il colore 7 si disegna nero.
    const RS_Color savedBackground = m_colorBackground;
    const RS_Color savedContrast = m_colorBackgroundForContrast;
    setBackground(RS_Color(255, 255, 255));

    painter->setDrawSelectedOnly(false);

    drawPaperViewports(painter, graphic, paper);

    setBackground(savedBackground, savedContrast);
}
