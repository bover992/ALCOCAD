/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadstatusbar.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QTimer>

#include "lc_actiongroupmanager.h"
#include "lc_snapmanager.h"

namespace {
// Icone disegnate al volo, nello stile lineare della barra di stato di AutoCAD.
QIcon makeIcon(const QString& kind) {
    QIcon icon;
    for (const bool on : {false, true}) {
        QPixmap pm(40, 40);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor c = on ? QColor(0x4a, 0xb4, 0xf0) : QColor(0xc8, 0xcc, 0xd0);
        QPen pen(c, 3.0);
        p.setPen(pen);
        if (kind == "grid") {
            for (int i = 8; i <= 32; i += 8) {
                p.drawLine(i, 6, i, 34);
                p.drawLine(6, i, 34, i);
            }
        } else if (kind == "snap") {
            p.setBrush(c);
            for (int x = 8; x <= 32; x += 8)
                for (int y = 8; y <= 32; y += 8)
                    p.drawEllipse(QPointF(x, y), 1.8, 1.8);
        } else if (kind == "ortho") {
            p.drawLine(10, 6, 10, 30);
            p.drawLine(10, 30, 34, 30);
        } else if (kind == "polar") {
            p.drawLine(6, 32, 34, 32);
            p.drawLine(6, 32, 30, 10);
            p.drawArc(QRectF(-8, 18, 28, 28), 0, 42 * 16);
        } else if (kind == "osnap") {
            p.drawRect(QRectF(11, 11, 18, 18));
            p.drawLine(20, 2, 20, 11);
            p.drawLine(20, 29, 20, 38);
            p.drawLine(2, 20, 11, 20);
            p.drawLine(29, 20, 38, 20);
        } else if (kind == "lweight") {
            for (int i = 0; i < 3; ++i) {
                QPen lp(c, 2.0 + i * 2.5);
                p.setPen(lp);
                p.drawLine(6, 10 + i * 10, 34, 10 + i * 10);
            }
        }
        p.end();
        icon.addPixmap(pm, QIcon::Normal, on ? QIcon::On : QIcon::Off);
    }
    return icon;
}
}

LC_AcadStatusBar::LC_AcadStatusBar(LC_ActionGroupManager* agm, LC_SnapManager* snapManager, QWidget* parent)
    : QWidget(parent), m_agm(agm), m_snapManager(snapManager) {
    setObjectName("AcadStatusBar");
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 0, 4, 0);
    layout->setSpacing(2);
    auto* model = new QLabel(tr("MODELLO"), this);
    model->setObjectName("AcadStatusModel");
    layout->addWidget(model);
    addToggle("ViewGrid", "grid", tr("Griglia (F7)"));
    addToggle("SnapGrid", "snap", tr("Snap alla griglia (F9)"));
    addToggle("RestrictOrthogonal", "ortho", tr("Orto (F8)"));
    addToggle("SnapAngle", "polar", tr("Puntamento polare"));

    // Osnap: acceso/spento con un clic (F3), freccia per scegliere i modi.
    m_osnap = new QToolButton(this);
    m_osnap->setObjectName("AcadStatusButton");
    m_osnap->setIcon(makeIcon("osnap"));
    m_osnap->setIconSize(QSize(20, 20));
    m_osnap->setCheckable(true);
    m_osnap->setAutoRaise(true);
    m_osnap->setFocusPolicy(Qt::NoFocus);
    m_osnap->setToolTip(tr("Snap ad oggetto (F3)"));
    m_osnap->setPopupMode(QToolButton::MenuButtonPopup);
    auto* menu = new QMenu(m_osnap);
    const QList<QPair<QString, QString>> modes{{"SnapEnd", tr("Finale")},
                                               {"SnapMiddle", tr("Punto medio")},
                                               {"SnapCenter", tr("Centro")},
                                               {"SnapIntersection", tr("Intersezione")},
                                               {"SnapEntity", tr("Vicino")},
                                               {"SnapDistance", tr("Distanza")}};
    for (const auto& m : modes) {
        if (QAction* a = m_agm->getActionByName(m.first)) {
            QAction* item = menu->addAction(a->icon(), m.second);
            item->setCheckable(true);
            item->setChecked(a->isChecked());
            connect(item, &QAction::triggered, a, &QAction::trigger);
            connect(a, &QAction::toggled, item, &QAction::setChecked);
        }
    }
    m_osnap->setMenu(menu);
    connect(m_osnap, &QToolButton::clicked, this, [this]() {
        if (m_snapManager != nullptr) {
            m_snapManager->toggleTemporarySnapFree();
        }
        refreshOsnap();
    });
    layout->addWidget(m_osnap);
    refreshOsnap();

    // F3 e gli altri comandi cambiano lo stato dell'osnap: si tiene allineato.
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &LC_AcadStatusBar::refreshOsnap);
    timer->start(400);
}

QToolButton* LC_AcadStatusBar::addToggle(const QString& actionName, const QString& iconKind, const QString& tip) {
    QAction* action = m_agm != nullptr ? m_agm->getActionByName(actionName) : nullptr;
    auto* button = new QToolButton(this);
    button->setObjectName("AcadStatusButton");
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIconSize(QSize(20, 20));
    if (action != nullptr) {
        button->setDefaultAction(action);
    }
    button->setIcon(makeIcon(iconKind));
    button->setToolTip(tip);
    button->setText(QString());
    if (action != nullptr) {
        // setDefaultAction rimette icona e testo dell'azione: si tengono i nostri.
        const QIcon icon = button->icon();
        connect(action, &QAction::changed, button, [button, icon, tip]() {
            button->setIcon(icon);
            button->setToolTip(tip);
        });
    }
    layout()->addWidget(button);
    return button;
}

void LC_AcadStatusBar::refreshOsnap() {
    if (m_osnap != nullptr) {
        m_osnap->setChecked(m_snapManager == nullptr || !m_snapManager->isTemporarySnapFree());
    }
}
