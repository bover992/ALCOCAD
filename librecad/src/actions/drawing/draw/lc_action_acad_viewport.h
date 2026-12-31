/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** FINESTRE: nuova finestra sul modello in un layout.
**
****************************************************************************/
#ifndef LC_ACTION_ACAD_VIEWPORT_H
#define LC_ACTION_ACAD_VIEWPORT_H

#include "lc_undoabledocumentmodificationaction.h"

class LC_ActionAcadViewport : public LC_UndoableDocumentModificationAction {
    Q_OBJECT
public:
    explicit LC_ActionAcadViewport(LC_ActionContext* actionContext);
    void init(int status) override;
    bool acadEnter() override;

protected:
    enum Status { SetCorner1 = InitialActionStatus, SetCorner2 };
    RS_Vector m_a{false}, m_b{false};
    void pick(const RS_Vector& point);
    void fitSheet();
    void onMouseMoveEvent(int status, const LC_MouseEvent* e) override;
    void onMouseLeftButtonRelease(int status, const LC_MouseEvent* e) override;
    void onMouseRightButtonRelease(int status, const LC_MouseEvent* e) override;
    void onCoordinateEvent(int status, bool isZero, const RS_Vector& pos) override;
    bool doProcessCommand(int status, const QString& command) override;
    bool doTriggerModifications(LC_DocumentModificationBatch& ctx) override;
    void updateActionPrompt() override;
    RS2::CursorType doGetMouseCursor(int status) override;
};

#endif // LC_ACTION_ACAD_VIEWPORT_H
