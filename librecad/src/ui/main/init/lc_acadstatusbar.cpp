/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadstatusbar.h"

#include <QAction>
#include <QActionGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QToolBar>
#include <QToolButton>
#include <QTimer>

#include "lc_actiongroupmanager.h"
#include "lc_snapmanager.h"
#include "rs_settings.h"

namespace {
// Icone disegnate al volo, nello stile lineare della barra di stato di AutoCAD.
QIcon makeIcon(const QString& kind) {
    QIcon icon;
    for (const bool on : {false, true}) {
        QPixmap pm(40, 40);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor c = on ? QColor(0xff, 0xff, 0xff) : QColor(0xd2, 0xd6, 0xdb);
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
        } else if (kind == "dyn") {
            p.drawRect(QRectF(5, 12, 22, 14));
            p.drawLine(31, 8, 31, 34);
            p.drawLine(27, 8, 35, 8);
            p.drawLine(27, 34, 35, 34);
        } else if (kind == "ortho") {
            p.drawLine(10, 6, 10, 30);
            p.drawLine(10, 30, 34, 30);
        } else if (kind == "polar") {
            p.drawLine(6, 32, 34, 32);
            p.drawLine(6, 32, 30, 10);
            p.drawArc(QRectF(-8, 18, 28, 28), 0, 42 * 16);
        } else if (kind == "iso") {
            p.drawLine(20, 4, 20, 22);
            p.drawLine(20, 22, 5, 31);
            p.drawLine(20, 22, 35, 31);
            p.drawLine(5, 13, 20, 4);
            p.drawLine(35, 13, 20, 4);
        } else if (kind == "track") {
            p.drawLine(4, 30, 36, 30);
            QPen d(c, 2.0, Qt::DashLine);
            p.setPen(d);
            p.drawLine(20, 4, 20, 30);
            p.setPen(pen);
            p.drawRect(QRectF(15, 25, 10, 10));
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
        } else if (kind == "transp") {
            p.setBrush(QColor(c.red(), c.green(), c.blue(), 90));
            p.drawRect(QRectF(5, 5, 20, 20));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(15, 15, 20, 20));
        } else if (kind == "cycle") {
            p.drawRect(QRectF(5, 5, 18, 18));
            p.drawRect(QRectF(13, 13, 18, 18));
            p.drawArc(QRectF(20, 20, 16, 16), 90 * 16, -270 * 16);
        } else if (kind == "anno") {
            p.drawLine(8, 32, 20, 6);
            p.drawLine(20, 6, 32, 32);
            p.drawLine(13, 22, 27, 22);
        } else if (kind == "gear") {
            p.drawEllipse(QPointF(20, 20), 7, 7);
            for (int a = 0; a < 8; ++a) {
                const double r = a * M_PI / 4;
                p.drawLine(QPointF(20 + 10 * cos(r), 20 + 10 * sin(r)), QPointF(20 + 15 * cos(r), 20 + 15 * sin(r)));
            }
        } else if (kind == "units") {
            p.drawRect(QRectF(4, 12, 32, 16));
            for (int x = 10; x <= 30; x += 5) p.drawLine(x, 12, x, x % 10 == 0 ? 22 : 18);
        } else if (kind == "qprops") {
            p.drawRect(QRectF(6, 6, 28, 28));
            p.drawLine(11, 14, 29, 14);
            p.drawLine(11, 20, 29, 20);
            p.drawLine(11, 26, 23, 26);
        } else if (kind == "isolate") {
            p.drawEllipse(QPointF(20, 20), 14, 9);
            p.setBrush(c);
            p.drawEllipse(QPointF(20, 20), 4, 4);
        } else if (kind == "clean") {
            p.drawRect(QRectF(5, 8, 30, 24));
            p.drawLine(5, 14, 35, 14);
            p.drawLine(14, 20, 26, 26);
            p.drawLine(26, 20, 14, 26);
        } else if (kind == "lock") {
            p.drawRoundedRect(QRectF(9, 18, 22, 16), 2, 2);
            p.drawArc(QRectF(on ? 13 : 19, 6, 14, 22), 0, 180 * 16);
        } else if (kind == "vpscale") {
            p.drawRect(QRectF(5, 8, 30, 24));
            p.drawRect(QRectF(10, 20, 11, 8));
            p.drawLine(23, 17, 30, 12);
        } else if (kind == "custom") {
            for (int y = 11; y <= 29; y += 9) p.drawLine(7, y, 33, y);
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
    layout->setSpacing(1);

    // MODELLO / CARTA, come il pulsante di AutoCAD.
    m_model = new QToolButton(this);
    m_model->setObjectName("AcadStatusModel");
    m_model->setText(tr("MODELLO"));
    m_model->setAutoRaise(true);
    m_model->setFocusPolicy(Qt::NoFocus);
    m_model->setToolTip(tr("Spazio modello o carta"));
    connect(m_model, &QToolButton::clicked, this, [this]() { if (toggleModel) toggleModel(); });
    auto* sheet = new QToolButton(this);
    sheet->setObjectName("AcadStatusSheet");
    sheet->setAutoRaise(true);
    sheet->setFocusPolicy(Qt::NoFocus);
    sheet->setToolTip(tr("Formato del foglio del layout: clic per Imposta pagina"));
    sheet->hide();
    connect(sheet, &QToolButton::clicked, this, [this]() { if (pageSetup) pageSetup(); });
    layout->addWidget(sheet);
    layout->addWidget(m_model);
    auto* watch = new QTimer(this);
    connect(watch, &QTimer::timeout, this, [this, sheet]() {
        const QString format = sheetText ? sheetText() : QString();
        if (sheet->text() != format) sheet->setText(format);
        if (sheet->isHidden() != format.isEmpty()) sheet->setVisible(!format.isEmpty());
        const QString text = isPaper && isPaper() ? tr("CARTA") : tr("MODELLO");
        if (m_model->text() != text) m_model->setText(text);
    });
    watch->start(250);
    m_buttons.insert(QStringLiteral("model"), m_model);
    m_titles.insert(QStringLiteral("model"), tr("Modello o carta"));

    // Griglia (F7) con impostazioni.
    QToolButton* grid = addToggle("grid", "ViewGrid", "grid", tr("Mostra griglia del disegno - F7"));
    grid->setPopupMode(QToolButton::MenuButtonPopup);
    {
        auto* m = new QMenu(grid);
        addMenuAction(m, "OptionsDrawing", tr("Impostazioni griglia..."));
        grid->setMenu(m);
    }
    // Snap (F9).
    QToolButton* snap = addToggle("snap", "SnapGrid", "snap", tr("Snap al cursore della griglia - F9"));
    snap->setPopupMode(QToolButton::MenuButtonPopup);
    {
        auto* m = new QMenu(snap);
        addMenuAction(m, "SnapAngle", tr("Snap polare"));
        addMenuAction(m, "SnapGrid", tr("Snap griglia"));
        m->addSeparator();
        addMenuAction(m, "OptionsDrawing", tr("Impostazioni snap..."));
        snap->setMenu(m);
    }
    // Input dinamico (F12).
    m_dyn = addButton("dyn", "dyn", tr("Input dinamico - F12"), true);
    connect(m_dyn, &QToolButton::clicked, this, [this](bool on) {
        LC_SET_ONE("Widgets", "DynamicInput", on);
    });
    // Orto (F8).
    addToggle("ortho", "RestrictOrthogonal", "ortho", tr("Limita il cursore ortogonalmente - F8"));
    // Polare (F10) con gli angoli.
    QToolButton* polar = addToggle("polar", "SnapAngle", "polar", tr("Puntamento polare - F10"));
    polar->setPopupMode(QToolButton::MenuButtonPopup);
    {
        auto* m = new QMenu(polar);
        auto* group = new QActionGroup(m);
        const int current = LC_GET_ONE_INT("Snap", "AlcoPolarAngle", 90);
        for (const QString& a : {QStringLiteral("90"), QStringLiteral("45"), QStringLiteral("30"),
                                 QStringLiteral("22.5"), QStringLiteral("18"), QStringLiteral("15"),
                                 QStringLiteral("10"), QStringLiteral("5")}) {
            QAction* act = m->addAction(QStringLiteral("%1, %2, %3, %4...").arg(
                a, QString::number(a.toDouble() * 2), QString::number(a.toDouble() * 3),
                QString::number(a.toDouble() * 4)));
            act->setCheckable(true);
            act->setChecked(qRound(a.toDouble() * 10) == current * 10 || (a == "22.5" && current == 22));
            group->addAction(act);
            connect(act, &QAction::triggered, this, [a]() {
                LC_SET_ONE("Snap", "AlcoPolarAngle", static_cast<int>(a.toDouble()));
            });
        }
        m->addSeparator();
        addMenuAction(m, "OptionsDrawing", tr("Impostazioni puntamento..."));
        polar->setMenu(m);
    }
    // Isodraft.
    m_iso = addButton("iso", "iso", tr("Disegno assonometrico"), true);
    m_iso->setPopupMode(QToolButton::MenuButtonPopup);
    {
        auto* m = new QMenu(m_iso);
        addMenuAction(m, "ViewGridIsoLeft", tr("Isopiano sinistro"));
        addMenuAction(m, "ViewGridIsoTop", tr("Isopiano superiore"));
        addMenuAction(m, "ViewGridIsoRight", tr("Isopiano destro"));
        m_iso->setMenu(m);
    }
    connect(m_iso, &QToolButton::clicked, this, [this](bool on) {
        if (m_agm == nullptr) return;
        if (QAction* a = m_agm->getActionByName(on ? QStringLiteral("ViewGridIsoTop") : QStringLiteral("ViewGridOrtho")))
            a->trigger();
    });
    // Puntamento snap a oggetto (F11).
    addToggle("track", "SnapVisualShowFarGuides", "track", tr("Mostra linee di puntamento snap - F11"));

    // Osnap 2D: acceso/spento con un clic (F3), freccia per scegliere i modi.
    m_osnap = addButton("osnap", "osnap", tr("Snap al cursore dei punti di riferimento 2D - F3"), true);
    m_osnap->setPopupMode(QToolButton::MenuButtonPopup);
    auto* menu = new QMenu(m_osnap);
    const QList<QPair<QString, QString>> modes{{"SnapEnd", tr("Punto finale")},
                                               {"SnapMiddle", tr("Punto medio")},
                                               {"SnapCenter", tr("Centro")},
                                               {"SnapIntersection", tr("Intersezione")},
                                               {"SnapEntity", tr("Vicino")},
                                               {"SnapDistance", tr("Distanza")},
                                               {"SnapMiddleManual", tr("Punto medio tra due punti")}};
    for (const auto& m : modes) {
        if (QAction* a = m_agm != nullptr ? m_agm->getActionByName(m.first) : nullptr) {
            QAction* item = menu->addAction(a->icon(), m.second);
            item->setCheckable(a->isCheckable());
            item->setChecked(a->isChecked());
            connect(item, &QAction::triggered, a, &QAction::trigger);
            connect(a, &QAction::toggled, item, &QAction::setChecked);
        }
    }
    menu->addSeparator();
    addMenuAction(menu, "OptionsDrawing", tr("Impostazioni snap ad oggetto..."));
    m_osnap->setMenu(menu);
    connect(m_osnap, &QToolButton::clicked, this, [this]() {
        if (m_snapManager != nullptr) {
            m_snapManager->toggleTemporarySnapFree();
        }
        refreshOsnap();
    });

    // Spessore linea: acceso = spessori visibili (non "bozza").
    m_lweight = addButton("lweight", "lweight", tr("Mostra/nascondi spessore linea"), true);
    connect(m_lweight, &QToolButton::clicked, this, [this]() {
        if (QAction* a = m_agm != nullptr ? m_agm->getActionByName(QStringLiteral("ViewLinesDraft")) : nullptr)
            a->trigger();
    });
    // Trasparenza e ciclo di selezione (impostazioni ricordate).
    QToolButton* transp = addButton("transp", "transp", tr("Mostra/nascondi trasparenza"), true);
    transp->setChecked(LC_GET_ONE_BOOL("Appearance", "AlcoTransparency", false));
    connect(transp, &QToolButton::clicked, this, [](bool on) { LC_SET_ONE("Appearance", "AlcoTransparency", on); });
    QToolButton* cycle = addButton("cycle", "cycle", tr("Ciclo di selezione"), true);
    cycle->setChecked(LC_GET_ONE_BOOL("Selection", "AlcoCycling", false));
    connect(cycle, &QToolButton::clicked, this, [](bool on) { LC_SET_ONE("Selection", "AlcoCycling", on); });

    // Finestra di layout selezionata o attiva: blocco e scala, come in AutoCAD.
    m_vpLock = addButton("vplock", "lock", tr("Blocca/sblocca finestra"), true);
    connect(m_vpLock, &QToolButton::clicked, this, [this](bool on) { if (setViewportLocked) setViewportLocked(on); });
    m_vpScale = addButton("vpscale", "vpscale", tr("Scala della finestra selezionata"), false);
    m_vpScale->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_vpScale->setPopupMode(QToolButton::InstantPopup);
    {
        auto* m = new QMenu(m_vpScale);
        connect(m, &QMenu::aboutToShow, this, [this, m]() {
            m->clear();
            QString hint;
            const double now = viewportScale ? viewportScale(&hint) : 0.0;
            const QString current = lc_acad::scaleName(scales ? scales() : lc_acad::drawingScales(nullptr), now, hint);
            for (const lc_acad::Scale& sc : scales ? scales() : lc_acad::drawingScales(nullptr)) {
                QAction* act = m->addAction(sc.name);
                act->setCheckable(true);
                act->setChecked(sc.name == current);
                connect(act, &QAction::triggered, this, [this, sc]() {
                    if (setViewportScale) setViewportScale(sc);
                    refreshStates();
                });
            }
        });
        m_vpScale->setMenu(m);
    }
    // Scala annotativa.
    QToolButton* anno = addButton("annoscale", "anno", tr("Scala annotativa della vista corrente"), false);
    anno->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    anno->setText(LC_GET_ONE_STR("Appearance", "AlcoAnnoScale", "1:1"));
    anno->setPopupMode(QToolButton::InstantPopup);
    {
        auto* m = new QMenu(anno);
        connect(m, &QMenu::aboutToShow, this, [this, m, anno]() {
            m->clear();
            for (const lc_acad::Scale& sc : scales ? scales() : lc_acad::drawingScales(nullptr)) {
                QAction* act = m->addAction(sc.name);
                act->setCheckable(true);
                act->setChecked(anno->text() == sc.name);
                connect(act, &QAction::triggered, this, [anno, name = sc.name]() {
                    anno->setText(name);
                    LC_SET_ONE("Appearance", "AlcoAnnoScale", name);
                });
            }
        });
        anno->setMenu(m);
    }
    // Area di lavoro.
    QToolButton* ws = addButton("workspace", "gear", tr("Cambia area di lavoro"), false);
    ws->setPopupMode(QToolButton::InstantPopup);
    {
        auto* m = new QMenu(ws);
        QAction* a = m->addAction(tr("Disegno e annotazione"));
        a->setCheckable(true);
        a->setChecked(true);
        m->addSeparator();
        addMenuAction(m, "OptionsGeneral", tr("Impostazioni area di lavoro..."));
        ws->setMenu(m);
    }
    // Unita'.
    QToolButton* units = addButton("units", "units", tr("Unita' correnti: Decimali"), false);
    connect(units, &QToolButton::clicked, this, [this]() {
        if (QAction* a = m_agm != nullptr ? m_agm->getActionByName(QStringLiteral("OptionsDrawing")) : nullptr)
            a->trigger();
    });
    // Proprieta' rapide (tavolozza Proprieta').
    QToolButton* qp = addButton("qprops", "qprops", tr("Proprieta' rapide"), false);
    connect(qp, &QToolButton::clicked, this, [this]() {
        if (QWidget* w = window()) {
            if (auto* dock = w->findChild<QWidget*>(QStringLiteral("property_sheet"))) {
                dock->setVisible(!dock->isVisible());
                if (dock->isVisible()) dock->raise();
            }
        }
    });
    // Isola oggetti.
    QToolButton* iso = addButton("isolate", "isolate", tr("Isola oggetti"), false);
    iso->setPopupMode(QToolButton::InstantPopup);
    {
        auto* m = new QMenu(iso);
        addMenuAction(m, "LayersToggleView", tr("Nascondi layer corrente"));
        addMenuAction(m, "LayersDefreezeAll", tr("Termina isolamento oggetti"));
        iso->setMenu(m);
    }
    // Pulisci schermo (Ctrl+0).
    QToolButton* clean = addButton("clean", "clean", tr("Pulisci schermo - Ctrl+0"), false);
    connect(clean, &QToolButton::clicked, this, [this]() { if (cleanScreen) cleanScreen(); });

    // Personalizzazione: quali pulsanti mostrare, come in AutoCAD.
    auto* custom = new QToolButton(this);
    custom->setObjectName("AcadStatusButton");
    custom->setAutoRaise(true);
    custom->setFocusPolicy(Qt::NoFocus);
    custom->setIcon(makeIcon("custom"));
    custom->setIconSize(QSize(20, 20));
    custom->setToolTip(tr("Personalizzazione"));
    custom->setPopupMode(QToolButton::InstantPopup);
    auto* cm = new QMenu(custom);
    for (auto it = m_titles.cbegin(); it != m_titles.cend(); ++it) {
        QAction* a = cm->addAction(it.value());
        a->setCheckable(true);
        const QString id = it.key();
        a->setChecked(LC_GET_ONE_BOOL("StatusBar", "show_" + id, !QStringList({"transp", "units", "qprops"}).contains(id)));
        connect(a, &QAction::toggled, this, [this, id](bool on) {
            LC_SET_ONE("StatusBar", "show_" + id, on);
            applyVisibility();
        });
    }
    {
        QAction* a = new QAction(tr("Coordinate"), cm);
        a->setCheckable(true);
        a->setChecked(LC_GET_ONE_BOOL("StatusBar", "show_coords", false));
        connect(a, &QAction::toggled, this, [this](bool on) {
            LC_SET_ONE("StatusBar", "show_coords", on);
            refreshStates();
        });
        cm->insertAction(cm->actions().value(0), a);
    }
    custom->setMenu(cm);
    layout->addWidget(custom);
    applyVisibility();

    refreshStates();
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &LC_AcadStatusBar::refreshStates);
    timer->start(400);
}

QToolButton* LC_AcadStatusBar::addButton(const QString& id, const QString& iconKind, const QString& tip,
                                         bool checkable) {
    auto* button = new QToolButton(this);
    button->setObjectName("AcadStatusButton");
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIconSize(QSize(20, 20));
    button->setIcon(makeIcon(iconKind));
    button->setToolTip(tip);
    button->setCheckable(checkable);
    layout()->addWidget(button);
    m_buttons.insert(id, button);
    QString title = tip;
    const int dash = title.indexOf(QStringLiteral(" - "));
    if (dash > 0) title = title.left(dash);
    m_titles.insert(id, title);
    return button;
}

QToolButton* LC_AcadStatusBar::addToggle(const QString& id, const QString& actionName, const QString& iconKind,
                                         const QString& tip) {
    QAction* action = m_agm != nullptr ? m_agm->getActionByName(actionName) : nullptr;
    QToolButton* button = addButton(id, iconKind, tip, true);
    if (action != nullptr) {
        button->setChecked(action->isChecked());
        connect(button, &QToolButton::clicked, action, [action, button]() {
            action->trigger();
            button->setChecked(action->isChecked());
        });
        connect(action, &QAction::toggled, button, &QToolButton::setChecked);
    }
    return button;
}

void LC_AcadStatusBar::addMenuAction(QMenu* menu, const QString& actionName, const QString& text) {
    QAction* a = m_agm != nullptr ? m_agm->getActionByName(actionName) : nullptr;
    if (a == nullptr) return;
    QAction* item = menu->addAction(text);
    item->setCheckable(a->isCheckable());
    item->setChecked(a->isChecked());
    connect(item, &QAction::triggered, a, &QAction::trigger);
    if (a->isCheckable()) connect(a, &QAction::toggled, item, &QAction::setChecked);
}

void LC_AcadStatusBar::applyVisibility() {
    for (auto it = m_buttons.cbegin(); it != m_buttons.cend(); ++it) {
        const QString id = it.key();
        it.value()->setVisible(LC_GET_ONE_BOOL("StatusBar", "show_" + id, !QStringList({"transp", "units", "qprops"}).contains(id)));
    }
}

void LC_AcadStatusBar::refreshStates() {
    if (m_vpScale != nullptr) {
        QString hint;
        const double factor = viewportScale ? viewportScale(&hint) : 0.0;
        m_vpScale->setVisible(factor > 0.0);
        m_vpLock->setVisible(factor > 0.0);
        if (factor > 0.0) {
            const QString name = lc_acad::scaleName(scales ? scales() : lc_acad::drawingScales(nullptr), factor, hint);
            m_vpScale->setText(name.isEmpty() ? QString::number(factor, 'g', 5) : name);
            m_vpLock->setChecked(viewportLocked && viewportLocked());
        }
    }
    refreshOsnap();
    if (QWidget* w = window()->findChild<QToolBar*>(QStringLiteral("TBCoordinates"))) {
        const bool show = LC_GET_ONE_BOOL("StatusBar", "show_coords", false);
        if (w->isHidden() == show) w->setVisible(show);
    }
    if (m_dyn != nullptr) m_dyn->setChecked(LC_GET_ONE_BOOL("Widgets", "DynamicInput", true));
    if (m_lweight != nullptr) {
        QAction* a = m_agm != nullptr ? m_agm->getActionByName(QStringLiteral("ViewLinesDraft")) : nullptr;
        m_lweight->setChecked(a == nullptr || !a->isChecked());
    }
    if (m_iso != nullptr && m_agm != nullptr) {
        QAction* o = m_agm->getActionByName(QStringLiteral("ViewGridOrtho"));
        m_iso->setChecked(o != nullptr && !o->isChecked());
    }
}

void LC_AcadStatusBar::refreshOsnap() {
    if (m_osnap != nullptr) {
        m_osnap->setChecked(m_snapManager == nullptr || !m_snapManager->isTemporarySnapFree());
    }
}
