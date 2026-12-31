/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2025 LibreCAD.org
 * Copyright (C) 2025 sand1024
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */

#include "lc_undoabledocumentmodificationaction.h"

#include "lc_undosection.h"
#include "rs_graphic.h"
#include "rs_preview.h"

namespace {
/** ALCOCAD: comandi che in AutoCAD si chiudono dopo un solo oggetto. */
bool endsAfterOne(const RS2::ActionType type) {
    switch (type) {
        case RS2::ActionDrawCircleCenterPoint: case RS2::ActionDrawCircleCenterRadius:
        case RS2::ActionDrawCircle2Points: case RS2::ActionDrawCircle2PointsRadius:
        case RS2::ActionDrawCircle3Points: case RS2::ActionDrawCircleTan2EntitiesRadius:
        case RS2::ActionDrawCircleTan3Entities:
        case RS2::ActionDrawArc: case RS2::ActionDrawArc3P: case RS2::ActionDrawArcAngleLen:
        case RS2::ActionDrawArc2PAngle: case RS2::ActionDrawArc2PRadius:
        case RS2::ActionDrawArc2PLength: case RS2::ActionDrawArc2PHeight: case RS2::ActionDrawArcTangential:
        case RS2::ActionDrawEllipseAxis: case RS2::ActionDrawEllipseArcAxis: case RS2::ActionDrawEllipse4Points:
        case RS2::ActionDrawRectangle1Point: case RS2::ActionDrawRectangle2Points:
        case RS2::ActionDrawRectangle3Points: case RS2::ActionDrawLinePolygonCenCor:
        case RS2::ActionDrawLinePolygonCenTan: case RS2::ActionDrawMText:
        case RS2::ActionDimLinear: case RS2::ActionDimLinearHor: case RS2::ActionDimLinearVer:
        case RS2::ActionDimAligned: case RS2::ActionDimRadial: case RS2::ActionDimDiametric:
        case RS2::ActionDimAngular: case RS2::ActionDimArc: case RS2::ActionDimOrdinate:
        case RS2::ActionDimLeader: case RS2::ActionModifyRound: case RS2::ActionModifyBevel:
        case RS2::ActionModifyMirror: case RS2::ActionModifyStretch: case RS2::ActionModifyCut:
            return true;
        default:
            return false;
    }
}
}

void LC_UndoableDocumentModificationAction::doTrigger() {
    const bool result = m_document->undoableModify(m_viewport, [this](LC_DocumentModificationBatch& ctx)->bool {
       const bool success = doTriggerModifications(ctx);
       ctx.success = success;
       return success;
    },
    [this](const LC_DocumentModificationBatch& ctx, [[maybe_unused]]RS_Document* doc)->void {
        doTriggerSelections(ctx);
    });
    doTriggerCompletion(result);
    if (result && endsAfterOne(rtti())) {
        // Come in AutoCAD il comando finisce; Invio o Spazio lo ripetono.
        deletePreviewAndHighlights();
        setStatus(-1);
    }
}

void LC_UndoableDocumentModificationAction::previewEntitiesToAdd(LC_DocumentModificationBatch &ctx) const {
    for (const auto e: std::as_const(ctx.entitiesToAdd)) {
        const RS2::EntityType rtti = e->rtti();
        if (rtti == RS2::EntityInsert || RS2::isDimensionalEntity(rtti)) {
            e->update();
        }
        else{
            e->calculateBorders();
        }
        m_preview->addEntity(e);
    }
}

bool LC_SingleEntityCreationAction::doTriggerModifications(LC_DocumentModificationBatch& ctx) {
    RS_Entity* e = doTriggerCreateEntity();
    if (e == nullptr) {
        return false;
    }
    ctx += e;
    return true;
}
