/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** TRATTEGGIO: punto interno con anteprima al passaggio e scheda "Creazione tratteggio".
**
****************************************************************************/
#ifndef LC_ACTION_ACAD_HATCH_H
#define LC_ACTION_ACAD_HATCH_H

#include <memory>

#include <QPointer>

#include "lc_patlibrary.h"
#include "lc_regionfinder.h"
#include "lc_undoabledocumentmodificationaction.h"

class LC_AcadHatchTab;
class RS_Hatch;

class LC_ActionAcadHatch : public LC_UndoableDocumentModificationAction {
    Q_OBJECT
public:
    explicit LC_ActionAcadHatch(LC_ActionContext* actionContext);
    ~LC_ActionAcadHatch() override;
    void init(int status) override;
    bool acadEnter() override;

protected:
    enum Status { PickPoint = InitialActionStatus, SelectObjects, MatchHatch };
    QPointer<LC_AcadHatchTab> m_tab;
    std::unique_ptr<LC_RegionFinder> m_finder;
    RS_Vector m_lo{false}, m_hi{false};
    std::vector<LC_RegionFinder::Region> m_regions;        // aree gia' scelte
    std::vector<LC_RegionFinder::Region> m_objectRegions;  // dai contorni selezionati
    QList<RS_Entity*> m_objects;
    LC_RegionFinder::Region m_hover;
    int m_face = -1;
    bool m_closing = false;

    void prepareFinder();
    void updateObjectRegions();
    std::vector<LC_RegionFinder::Region> chosen() const;
    RS_Hatch* makeHatch(const std::vector<LC_RegionFinder::Region>& regions) const;
    void showPreview();
    void refreshPreview();
    void undoLast();
    void apply();
    void onMouseMoveEvent(int status, const LC_MouseEvent* e) override;
    void onMouseLeftButtonRelease(int status, const LC_MouseEvent* e) override;
    void onMouseRightButtonRelease(int status, const LC_MouseEvent* e) override;
    bool doProcessCommand(int status, const QString& command) override;
    bool doTriggerModifications(LC_DocumentModificationBatch& ctx) override;
    void updateActionPrompt() override;
    RS2::CursorType doGetMouseCursor(int status) override;
};

#endif // LC_ACTION_ACAD_HATCH_H
