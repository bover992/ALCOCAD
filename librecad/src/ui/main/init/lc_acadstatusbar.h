/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Barra di stato come in AutoCAD LT 2027: MODELLO, griglia, snap, input
** dinamico, orto, polare, isodraft, puntamento, osnap 2D, spessore linea,
** trasparenza, ciclo di selezione, scala annotativa, area di lavoro,
** unita', isola oggetti, pulisci schermo e personalizzazione.
**
****************************************************************************/
#ifndef LC_ACADSTATUSBAR_H
#define LC_ACADSTATUSBAR_H

#include <functional>
#include <QMap>
#include "lc_scalelist.h"
#include <QWidget>

class QAction;
class QMenu;
class QToolButton;
class LC_ActionGroupManager;
class LC_SnapManager;

class LC_AcadStatusBar : public QWidget {
    Q_OBJECT
public:
    LC_AcadStatusBar(LC_ActionGroupManager* agm, LC_SnapManager* snapManager, QWidget* parent);
    void refreshOsnap();

    std::function<void()> cleanScreen;   ///< Ctrl+0
    std::function<void()> toggleModel;   ///< MODELLO / CARTA
    std::function<QString()> sheetText;  ///< formato del foglio del layout, vuoto nel Modello
    std::function<void()> pageSetup;
    std::function<bool()> isPaper;  // vero in un layout, fuori dalle finestre

    std::function<QList<lc_acad::Scale>()> scales;       ///< elenco scale del disegno
    std::function<double(QString*)> viewportScale;               ///< scala della finestra selezionata o attiva, 0 se nessuna
    std::function<void(const lc_acad::Scale&)> setViewportScale;
    std::function<bool()> viewportLocked;
    std::function<void(bool)> setViewportLocked;

private:
    QToolButton* m_vpScale = nullptr;
    QToolButton* m_vpLock = nullptr;
    QToolButton* addButton(const QString& id, const QString& iconKind, const QString& tip, bool checkable);
    QToolButton* addToggle(const QString& id, const QString& actionName, const QString& iconKind, const QString& tip);
    void addMenuAction(QMenu* menu, const QString& actionName, const QString& text);
    void applyVisibility();
    void refreshStates();
    LC_ActionGroupManager* m_agm = nullptr;
    LC_SnapManager* m_snapManager = nullptr;
    QToolButton* m_osnap = nullptr;
    QToolButton* m_model = nullptr;
    QToolButton* m_dyn = nullptr;
    QToolButton* m_lweight = nullptr;
    QToolButton* m_iso = nullptr;
    QMap<QString, QToolButton*> m_buttons;   ///< per la personalizzazione
    QMap<QString, QString> m_titles;
};

#endif
