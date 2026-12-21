/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Pulsanti della barra di stato come in AutoCAD: MODELLO, griglia, snap,
** orto, polare, osnap, spessore linea.
**
****************************************************************************/
#ifndef LC_ACADSTATUSBAR_H
#define LC_ACADSTATUSBAR_H

#include <QWidget>

class QAction;
class QToolButton;
class LC_ActionGroupManager;
class LC_SnapManager;

class LC_AcadStatusBar : public QWidget {
    Q_OBJECT
public:
    LC_AcadStatusBar(LC_ActionGroupManager* agm, LC_SnapManager* snapManager, QWidget* parent);
    void refreshOsnap();

private:
    QToolButton* addToggle(const QString& actionName, const QString& iconKind, const QString& tip);
    LC_ActionGroupManager* m_agm = nullptr;
    LC_SnapManager* m_snapManager = nullptr;
    QToolButton* m_osnap = nullptr;
};

#endif
