/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** OFFSET, TAGLIA ed ESTENDI con lo stesso flusso di AutoCAD.
**
****************************************************************************/
#ifndef LC_ACTION_ACAD_EDIT_H
#define LC_ACTION_ACAD_EDIT_H

#include <vector>

#include "lc_undoabledocumentmodificationaction.h"

/** OFFSET: distanza (o Punto), oggetto, lato; poi di nuovo oggetto, finche' non si preme Invio. */
class LC_ActionAcadOffset : public LC_UndoableDocumentModificationAction {
    Q_OBJECT
public:
    explicit LC_ActionAcadOffset(LC_ActionContext* actionContext);
    void init(int status) override;
    bool acadEnter() override;

protected:
    enum Status { SetDistance = InitialActionStatus, SetSecondPoint, SelectObject, SetSide };
    double m_distance = 0.0;      // 0 = attraverso un punto
    bool m_erase = false;
    bool m_multiple = false;
    RS_Vector m_first{false};
    RS_Vector m_side{false};
    RS_Entity* m_entity = nullptr;
    RS_Entity* m_created = nullptr;

    double distanceFor(const RS_Vector& side) const;
    void makeOffset(const RS_Vector& side, bool preview, LC_DocumentModificationBatch& ctx) const;
    void setDistance(double distance);
    void onMouseMoveEvent(int status, const LC_MouseEvent* e) override;
    void onMouseLeftButtonRelease(int status, const LC_MouseEvent* e) override;
    void onMouseRightButtonRelease(int status, const LC_MouseEvent* e) override;
    bool doProcessCommand(int status, const QString& command) override;
    bool doTriggerModifications(LC_DocumentModificationBatch& ctx) override;
    void doTriggerCompletion(bool success) override;
    void updateActionPrompt() override;
    RS2::CursorType doGetMouseCursor(int status) override;
};

/** TAGLIA/ESTENDI in modalita' rapida: tutti gli oggetti fanno da limite, Maiusc scambia i due comandi. */
class LC_ActionAcadTrim : public LC_UndoableDocumentModificationAction {
    Q_OBJECT
public:
    LC_ActionAcadTrim(LC_ActionContext* actionContext, bool extend);
    void init(int status) override;

    /** Tratto rettilineo o ad arco di un oggetto. */
    struct Segment {
        bool arc = false;
        RS_Vector a{0., 0.}, b{0., 0.};
        RS_Vector center{0., 0.};
        double radius = 0.0, start = 0.0, sweep = 0.0;
        RS_Vector at(double f) const;
        Segment sub(double f0, double f1) const;
        double fraction(const RS_Vector& p) const;
        double length() const;
        double bulge() const;
    };
    using Path = std::vector<Segment>;

protected:
    enum Status { SelectObject = InitialActionStatus };
    bool m_extend = false;
    RS_Entity* m_entity = nullptr;
    RS_Vector m_click{false};
    bool m_extendNow = false;

    static bool toPath(const RS_Entity* e, Path& path, bool& closed);
    static RS_Entity* fromPath(const RS_Entity* source, const Path& path);
    static Path slice(const Path& path, double t0, double t1);
    std::vector<double> cuts(const RS_Entity* source, const Path& path, bool closed) const;
    std::vector<RS_Vector> hits(const RS_Entity* source, const Segment& segment) const;
    /** Calcola il risultato; removed = parte tolta (o aggiunta), per l'anteprima. */
    bool compute(const RS_Entity* source, const RS_Vector& click, bool extend, std::vector<Path>& keep, Path& removed) const;
    void onMouseMoveEvent(int status, const LC_MouseEvent* e) override;
    void onMouseLeftButtonRelease(int status, const LC_MouseEvent* e) override;
    void onMouseRightButtonRelease(int status, const LC_MouseEvent* e) override;
    bool doTriggerModifications(LC_DocumentModificationBatch& ctx) override;
    void updateActionPrompt() override;
    RS2::CursorType doGetMouseCursor(int status) override;
};

#endif // LC_ACTION_ACAD_EDIT_H
