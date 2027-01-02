/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadribbon.h"
#include <QResizeEvent>

#include <QAction>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <QDockWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStyleOption>
#include <QTimer>

#include "lc_acadicons.h"
#include "lc_actiongroupmanager.h"

namespace {
constexpr int BIG_ICON = 32;
constexpr int SMALL_ICON = 18;
constexpr int SMALL_ROWS = 3;

void drawArrow(QPainter& p, const QPointF& c, const QColor& color) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPolygon(QPolygonF({{c.x() - 3.5, c.y() - 1.8}, {c.x() + 3.5, c.y() - 1.8}, {c.x(), c.y() + 2.2}}));
    p.restore();
}

/** Pulsante grande di AutoCAD: meta' alta = comando, meta' bassa (con freccia) = menu. */
class BigButton : public QToolButton {
public:
    using QToolButton::QToolButton;
    QString label;
    QMenu* dropMenu{nullptr};

    void setExtraWidth(const int extra) {
        if (extra == m_extra) return;
        m_extra = extra;
        updateGeometry();
    }
    QSize sizeHint() const override {
        int w = BIG_ICON + 8;
        for (const QString& line : label.split('\n')) w = qMax(w, fontMetrics().horizontalAdvance(line) + 8);
        if (dropMenu != nullptr && label.contains('\n')) w += 12;  // posto per la freccia
        return {w + m_extra, BIG_ICON + 6 + 2 * lineHeight() + 6};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

private:
    int m_extra{0};

protected:
    int lineHeight() const { return fontMetrics().height() - 1; }
    int split() const { return BIG_ICON + 6; }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const bool on = isChecked() && defaultAction() == nullptr;  // solo le tavolozze restano accese
        const bool hot = underMouse() && isEnabled();
        if (on || hot || isDown()) {
            p.setPen(on ? QColor(0x4f, 0x9f, 0xdc) : QColor(0x5f, 0x6b, 0x7c));
            p.setBrush(on ? QColor(0x47, 0x66, 0x84) : QColor(0x4d, 0x58, 0x69));
            p.drawRect(rect().adjusted(0, 0, -1, -1));
            if (dropMenu != nullptr && hot) p.drawLine(0, split(), width(), split());
        }
        icon().paint(&p, QRect((width() - BIG_ICON) / 2, 4, BIG_ICON, BIG_ICON), Qt::AlignCenter,
                     isEnabled() ? QIcon::Normal : QIcon::Disabled);
        p.setPen(isEnabled() ? QColor(0xe8, 0xea, 0xee) : QColor(0x86, 0x8e, 0x9a));
        const QStringList lines = label.split('\n');
        int y = split() + 1;
        for (const QString& line : lines) {
            p.drawText(QRect(0, y, width(), lineHeight() + 1), Qt::AlignCenter, line);
            y += lineHeight();
        }
        if (dropMenu != nullptr) {
            // Con due righe di scritta la freccia sta a destra dell'ultima, altrimenti sotto.
            if (lines.size() < 2) {
                drawArrow(p, {width() / 2.0, y + 6.0}, QColor(0xe0, 0xe3, 0xe8));
            } else {
                drawArrow(p, {width() - 5.0, y - lineHeight() / 2.0}, QColor(0xe0, 0xe3, 0xe8));
            }
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (dropMenu != nullptr && e->button() == Qt::LeftButton && e->position().y() > split()) {
            dropMenu->popup(mapToGlobal(QPoint(0, height())));
            return;
        }
        QToolButton::mousePressEvent(e);
    }
};
}

/** Titolo del pannello: se ci sono altri comandi mostra la freccia e li apre sotto la barra. */
class LC_AcadPanelTitle : public QWidget {
public:
    LC_AcadPanelTitle(const QString& text, QWidget* parent) : QWidget(parent), m_text(text) {
        setObjectName("AcadRibbonPanelTitle");
        setFixedHeight(17);
    }
    void setExtra(QFrame* popup) {
        m_popup = popup;
        update();
    }
    QSize sizeHint() const override { return {fontMetrics().horizontalAdvance(m_text) + 26, 17}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (m_popup != nullptr && underMouse()) p.fillRect(rect(), QColor(0x4d, 0x58, 0x69));
        p.setPen(QColor(0xd4, 0xd8, 0xde));
        const int tw = fontMetrics().horizontalAdvance(m_text);
        const int x = (width() - tw - (m_popup != nullptr ? 12 : 0)) / 2;
        p.drawText(QRect(x, 0, tw + 2, height()), Qt::AlignLeft | Qt::AlignVCenter, m_text);
        if (m_popup != nullptr) drawArrow(p, {x + tw + 9.0, height() / 2.0}, QColor(0xd4, 0xd8, 0xde));
    }
    void enterEvent(QEnterEvent*) override { update(); }
    void leaveEvent(QEvent*) override { update(); }
    void mousePressEvent(QMouseEvent* e) override {
        if (m_popup == nullptr || e->button() != Qt::LeftButton) return;
        m_popup->setMinimumWidth(parentWidget()->width());
        m_popup->adjustSize();
        m_popup->move(parentWidget()->mapToGlobal(QPoint(0, parentWidget()->height() - height())));
        m_popup->show();
    }

private:
    QString m_text;
    QPointer<QFrame> m_popup;
};

LC_AcadRibbon::LC_AcadRibbon(LC_ActionGroupManager* agm, QWidget* parent)
    : QWidget(parent), m_agm(agm) {
    setObjectName("AcadRibbon");
    setAttribute(Qt::WA_StyledBackground, true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_tabs = new QTabBar(this);
    m_tabs->setObjectName("AcadRibbonTabs");
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_tabs);

    m_pages = new QStackedWidget(this);
    m_pages->setObjectName("AcadRibbonPages");
    layout->addWidget(m_pages);

    connect(m_tabs, &QTabBar::currentChanged, m_pages, &QStackedWidget::setCurrentIndex);
    // Doppio clic sulla scheda: riduce/espande la barra, come in AutoCAD.
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this](int) {
        m_pages->setVisible(!m_pages->isVisible());
    });

    // Le stesse icone in barra, menu e accesso rapido.
    for (const QString& name : lc_acad::iconNames()) {
        if (QAction* a = m_agm->getActionByName(name)) a->setIcon(lc_acad::icon(name));
    }

    build();
    m_corePages = m_pages->count();
    int height = 0;
    for (int i = 0; i < m_pages->count(); ++i) {
        height = qMax(height, pageWidget(i)->sizeHint().height());
    }
    m_pages->setFixedHeight(height + 2);
    m_tabs->setCurrentIndex(0);
}

int LC_AcadRibbon::addPage(const QString& title) {
    // Ogni scheda scorre in orizzontale se lo schermo è stretto: i pulsanti non
    // vengono mai schiacciati né le scritte troncate.
    auto* scroll = new QScrollArea(m_pages);
    scroll->setObjectName("AcadRibbonScroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* page = new QWidget(scroll);
    page->setObjectName("AcadRibbonPage");
    auto* row = new QHBoxLayout(page);
    row->setContentsMargins(4, 2, 4, 0);
    row->setSpacing(0);
    row->setSizeConstraint(QLayout::SetMinimumSize);
    row->addStretch(1);
    scroll->setWidget(page);
    m_pages->addWidget(scroll);
    m_tabs->addTab(title);
    return m_pages->count() - 1;
}

int LC_AcadRibbon::openContextPage(const QString& title) {
    m_beforeContext = m_tabs->currentIndex();
    const int page = addPage(title);
    m_tabs->setTabTextColor(page, QColor(0x8f, 0xd1, 0x7f));
    m_tabs->setCurrentIndex(page);
    m_pages->show();
    return page;
}

void LC_AcadRibbon::closeContextPage(const int page) {
    if (page < 0 || page >= m_pages->count()) return;
    QWidget* widget = m_pages->widget(page);
    m_tabs->setCurrentIndex(m_beforeContext < page ? m_beforeContext : 0);
    m_tabs->removeTab(page);
    m_pages->removeWidget(widget);
    widget->deleteLater();
    m_pages->setCurrentIndex(m_tabs->currentIndex());
}

QToolButton* LC_AcadRibbon::plainBigButton(QWidget* parent, const QString& icon, const QString& label) {
    auto* button = new BigButton(parent);
    button->setObjectName("AcadRibbonBig");
    button->label = label;
    button->setIcon(lc_acad::icon(icon));
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolTip(QString(label).replace('\n', ' '));
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    return button;
}

QWidget* LC_AcadRibbon::pageWidget(const int page) const {
    auto* scroll = static_cast<QScrollArea*>(m_pages->widget(page));
    return scroll->widget();
}

LC_AcadRibbon::Panel LC_AcadRibbon::addPanel(const int page, const QString& title) {
    QWidget* pageWidget = this->pageWidget(page);
    auto* row = static_cast<QHBoxLayout*>(pageWidget->layout());

    Panel panel;
    panel.frame = new QFrame(pageWidget);
    panel.frame->setObjectName("AcadRibbonPanel");
    auto* v = new QVBoxLayout(panel.frame);
    v->setContentsMargins(2, 2, 2, 0);
    v->setSpacing(0);

    panel.content = new QHBoxLayout();
    panel.content->setSpacing(2);
    v->addLayout(panel.content, 1);

    panel.small = new QGridLayout();
    panel.small->setHorizontalSpacing(2);
    panel.small->setVerticalSpacing(0);
    panel.small->setContentsMargins(0, 0, 0, 0);
    panel.content->addLayout(panel.small);

    panel.title = new LC_AcadPanelTitle(title, panel.frame);
    v->addWidget(panel.title);

    // Prima dello stretch finale.
    row->insertWidget(row->count() - 1, panel.frame);
    return panel;
}

void LC_AcadRibbon::setupButton(QToolButton* button, const Item& item) {
    QAction* action = m_agm->getActionByName(item.action);
    if (action == nullptr) return;
    // Un'azione sola per volta: due sullo stesso pulsante si annullano a vicenda.
    if (QAction* old = button->defaultAction()) {
        disconnect(old, nullptr, button, nullptr);
        button->removeAction(old);
    }
    button->setDefaultAction(action);
    const QIcon own = lc_acad::icon(item.icon.isEmpty() ? item.action : item.icon);
    const QString label = item.label;
    const auto apply = [button, own, label]() {
        QString flat = label;
        flat.replace('\n', ' ');
        if (button->text() != flat) button->setText(flat);
        if (!own.isNull()) button->setIcon(own);
        if (button->toolTip() != flat) button->setToolTip(flat);
    };
    apply();
    // QToolButton riprende testo e icona dell'azione quando questa cambia.
    connect(action, &QAction::changed, button, apply);
}

QMenu* LC_AcadRibbon::makeMenu(QToolButton* button, const Items& menu, const bool relabel) {
    QMenu* m = nullptr;
    for (const Item& item : menu) {
        if (item.action.isEmpty()) {
            if (m != nullptr) m->addSeparator();
            continue;
        }
        QAction* target = m_agm->getActionByName(item.action);
        if (target == nullptr) continue;
        if (m == nullptr) {
            m = new QMenu(this);
            m->setObjectName("AcadRibbonMenu");
        }
        QIcon icon = lc_acad::icon(item.icon.isEmpty() ? item.action : item.icon);
        QAction* entry = m->addAction(icon.isNull() ? target->icon() : icon, item.label);
        connect(entry, &QAction::triggered, this, [this, button, item, relabel, target]() {
            // Come AutoCAD, il pulsante ricorda l'ultima voce usata.
            if (relabel) setupButton(button, item);
            QTimer::singleShot(0, target, &QAction::trigger);
        });
    }
    return m;
}

QToolButton* LC_AcadRibbon::bigButton(Panel& panel, const QString& actionName, const QString& label,
                                      const Items& menu) {
    if (m_agm->getActionByName(actionName) == nullptr) return nullptr;
    auto* button = new BigButton(panel.frame);
    button->setObjectName("AcadRibbonBig");
    button->label = label;
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    setupButton(button, {actionName, label});
    button->dropMenu = makeMenu(button, menu, false);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    panel.content->insertWidget(panel.content->count() - 1, button);
    return button;
}

void LC_AcadRibbon::placeSmall(Panel& panel, QToolButton* button) {
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIconSize(QSize(SMALL_ICON, SMALL_ICON));
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    button->setFixedHeight(24);
    panel.small->addWidget(button, panel.smallCount % SMALL_ROWS, panel.smallCount / SMALL_ROWS, Qt::AlignLeft);
    ++panel.smallCount;
}

QToolButton* LC_AcadRibbon::smallButton(Panel& panel, const QString& actionName, const QString& label,
                                        const Items& menu) {
    if (m_agm->getActionByName(actionName) == nullptr) return nullptr;
    auto* button = new QToolButton(panel.frame);
    button->setObjectName("AcadRibbonSmall");
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setupButton(button, {actionName, label});
    if (QMenu* m = makeMenu(button, menu, true)) {
        button->setPopupMode(QToolButton::MenuButtonPopup);
        button->setMenu(m);
    }
    placeSmall(panel, button);
    return button;
}

QToolButton* LC_AcadRibbon::iconButton(Panel& panel, const QString& actionName, const QString& label,
                                       const Items& menu) {
    QToolButton* button = smallButton(panel, actionName, label, menu);
    if (button != nullptr) {
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setObjectName("AcadRibbonIcon");
    }
    return button;
}

void LC_AcadRibbon::expandPanel(Panel& panel, const Items& items, const int columns) {
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setObjectName("AcadRibbonPopup");
    auto* grid = new QGridLayout(popup);
    grid->setContentsMargins(4, 4, 4, 4);
    grid->setSpacing(2);
    int n = 0;
    for (const Item& item : items) {
        if (m_agm->getActionByName(item.action) == nullptr) continue;
        auto* b = new QToolButton(popup);
        b->setObjectName("AcadRibbonIcon");
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setIconSize(QSize(SMALL_ICON, SMALL_ICON));
        b->setToolButtonStyle(columns <= 2 ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        setupButton(b, item);
        connect(b, &QToolButton::clicked, popup, &QWidget::hide);
        grid->addWidget(b, n / columns, n % columns, Qt::AlignLeft);
        ++n;
    }
    grid->setColumnStretch(columns, 1);
    popup->hide();
    if (n > 0) panel.title->setExtra(popup);
}

QToolButton* LC_AcadRibbon::dockButton(Panel& panel, const QString& dockName, const QString& label,
                                       const QString& icon, const bool big) {
    QToolButton* button = nullptr;
    if (big) {
        auto* b = new BigButton(panel.frame);
        b->label = label;
        b->setObjectName("AcadRibbonBig");
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        panel.content->insertWidget(panel.content->count() - 1, b);
        button = b;
    } else {
        button = new QToolButton(panel.frame);
        button->setObjectName("AcadRibbonIcon");
        placeSmall(panel, button);
    }
    button->setIcon(lc_acad::icon(icon));
    button->setCheckable(true);
    QString flat = label;
    button->setToolTip(flat.replace('\n', ' '));
    const auto find = [this, dockName]() { return window()->findChild<QDockWidget*>(dockName); };
    connect(button, &QToolButton::clicked, this, [this, find](const bool on) {
        if (QDockWidget* dock = find()) {
            // La stessa strada del menu: la scelta resta memorizzata.
            QAction* toggle = dock->toggleViewAction();
            if (toggle->isChecked() != on) toggle->trigger();
            if (on) dock->raise();
        }
    });
    // Acceso quando la tavolozza e' aperta, anche se la si chiude dalla sua X.
    QTimer::singleShot(0, this, [button, find]() {
        if (QDockWidget* dock = find()) {
            button->setChecked(!dock->isHidden());
            QObject::connect(dock->toggleViewAction(), &QAction::toggled, button, &QToolButton::setChecked);
        }
    });
    return button;
}

void LC_AcadRibbon::addWidgetPanel(const int page, const QString& title, QWidget* widget) {
    if (widget == nullptr) {
        return;
    }
    Panel panel = page == 0 && m_widgetSlots.contains(title) ? m_widgetSlots.value(title) : addPanel(page, title);
    widget->setParent(panel.frame);
    // Il menu a tendina dei layer deve restare leggibile, come in AutoCAD.
    widget->setMinimumWidth(qMin(qMax(widget->sizeHint().width(), 150), 180));
    if (title == tr("Layer")) {
        // Come AutoCAD: menu dei layer in alto, due file di comandi sotto.
        widget->setFixedHeight(22);
        widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        panel.small->addWidget(widget, 0, 0, 1, 6);
        const Items rows[2] = {
            {{"LayersToggleView", tr("Disattiva")}, {"EntityLayerHideOthers", tr("Isola")},
             {"LayersFreezeAll", tr("Congela")}, {"EntityLayerLock", tr("Blocca")},
             {"EntityLayerActivate", tr("Rendi corrente")}},
            {{"LayersDefreezeAll", tr("Attiva e scongela tutti i layer")}, {"LayersAdd", tr("Nuovo layer")},
             {"LayersRemove", tr("Elimina layer")}, {"LayersUnlockAll", tr("Sblocca tutti i layer")},
             {"SelectLayer", tr("Seleziona per layer")}}};
        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < rows[r].size(); ++c) {
                auto* b = new QToolButton(panel.frame);
                b->setObjectName("AcadRibbonIcon");
                b->setProperty("_iconAlways", true);  // dieci comandi: restano icone
                b->setAutoRaise(true);
                b->setFocusPolicy(Qt::NoFocus);
                b->setIconSize(QSize(SMALL_ICON, SMALL_ICON));
                b->setFixedHeight(24);
                setupButton(b, rows[r][c]);
                panel.small->addWidget(b, r + 1, c, Qt::AlignLeft);
            }
        }
        panel.small->setColumnStretch(5, 1);
    } else {
        panel.content->insertWidget(panel.content->count() - 1, widget);
    }
    widget->show();
    m_combos << qMakePair(widget, widget->minimumWidth());
    fitToWidth();
}

void LC_AcadRibbon::build() {
    // Schede, pannelli, ordine, nomi e menu di AutoCAD LT 2027 ("Disegno e
    // annotazione"), rilevati dal programma. I comandi che ALCOCAD non ha
    // ancora non compaiono.
    const Item line{};  // separatore
    const Items circleMenu{{"DrawCircle", tr("Centro, Raggio")}, line,
                           {"DrawCircle2P", tr("2 punti")}, {"DrawCircle3P", tr("3 punti")}, line,
                           {"DrawCircleTan2", tr("Tan, Tan, Raggio")}, {"DrawCircleTan3", tr("Tan, Tan, Tan")}};
    const Items arcMenu{{"DrawArc3P", tr("3 punti")}, line,
                        {"DrawArc", tr("Centro, Inizio, Fine")}, {"DrawArcAngleLen", tr("Centro, Inizio, Lunghezza"), "DrawArc"}, line,
                        {"DrawArc2PAngle", tr("Inizio, Fine, Angolo")}, {"DrawArc2PRadius", tr("Inizio, Fine, Raggio")},
                        {"DrawArc2PHeight", tr("Inizio, Fine, Altezza")}, {"DrawArc2PLength", tr("Inizio, Fine, Lunghezza")}, line,
                        {"DrawArcTangential", tr("Continua")}};
    const Items dimMenu{{"DimLinear", tr("Lineare"), "DimLinearHor"}, {"DimAligned", tr("Allineata")}, {"DimAngular", tr("Angolare")}, line,
                        {"DimArc", tr("Lunghezza arco")}, {"DimRadial", tr("Raggio")}, {"DimDiametric", tr("Diametro")}, line,
                        {"DimOrdinate", tr("Coordinata")}};
    const Items textMenu{{"DrawMText", tr("Testom")}, {"DrawText", tr("Riga singola")}};
    const Items orderMenu{{"OrderTop", tr("Porta in primo piano")}, {"OrderBottom", tr("Porta in secondo piano")},
                          {"OrderRaise", tr("Porta sopra gli oggetti")}, {"OrderLower", tr("Porta sotto gli oggetti")}};
    // ---------------- Inizio ----------------
    const int home = addPage(tr("Inizio"));
    {
        Panel p = addPanel(home, tr("Disegna"));
        bigButton(p, "DrawLine", tr("Linea"));
        bigButton(p, "DrawPolyline", tr("Polilinea"));
        bigButton(p, "DrawCircle", tr("Cerchio"), circleMenu);
        bigButton(p, "DrawArc3P", tr("Arco"), arcMenu);
        iconButton(p, "DrawLineRectangle2Points", tr("Rettangolo"),
                   {{"DrawLineRectangle2Points", tr("Rettangolo")}, {"DrawLinePolygonCenCor", tr("Poligono")}});
        iconButton(p, "DrawEllipseAxis", tr("Ellisse"),
                   {{"DrawEllipseAxis", tr("Centro")}, {"DrawEllipse4Points", tr("4 punti")}, line,
                    {"DrawEllipseArcAxis", tr("Arco ellittico")}});
        iconButton(p, "DrawHatch", tr("Tratteggio"));
        expandPanel(p, {{"DrawSplinePoints", tr("Spline: punti di adattamento")}, {"DrawSpline", tr("Spline: vertici di controllo")},
                        {"DrawPoint", tr("Punti multipli")}, {"DrawSliceDivideLine", tr("Dividi")},
                        {"DrawSliceDivideCircle", tr("Dividi cerchio o arco")}, {"DrawLineFree", tr("Mano libera")},
                        {"DrawLineParallel", tr("Parallela")}, {"DrawLineBisector", tr("Bisettrice")},
                        {"DrawLineTangent1", tr("Tangente")}, {"DrawImage", tr("Immagine")}}, 7);
    }
    {
        Panel p = addPanel(home, tr("Edita"));
        smallButton(p, "ModifyMove", tr("Sposta"));
        smallButton(p, "ModifyCopyAcad", tr("Copia"));
        smallButton(p, "ModifyStretch", tr("Stira"));
        smallButton(p, "ModifyRotate", tr("Ruota"));
        smallButton(p, "ModifyMirror", tr("Specchio"));
        smallButton(p, "ModifyScale", tr("Scala"));
        smallButton(p, "ModifyTrim", tr("Taglia"),
                    {{"ModifyTrim", tr("Taglia")}, {"ModifyExtendAcad", tr("Estendi"), "ModifyTrim2"}});
        iconButton(p, "ModifyRound", tr("Raccorda"), {{"ModifyRound", tr("Raccorda")}, {"ModifyBevel", tr("Cima")}});
        smallButton(p, "ModifyDuplicate", tr("Serie"));
        iconButton(p, "ModifyDelete", tr("Cancella"));
        iconButton(p, "BlocksExplode", tr("Esplodi"));
        iconButton(p, "ModifyOffset", tr("Offset"));
        expandPanel(p, {{"ModifyTrimAmount", tr("Modifica lunghezza")}, {"PolylineAdd", tr("Edita polilinea: aggiungi vertice")},
                        {"ModifyAlignRef", tr("Allinea"), "ModifyAlign"}, {"ModifyCut", tr("Spezza")},
                        {"ModifyBreakDivide", tr("Spezza in corrispondenza del punto")}, {"PolylineSegment", tr("Unisci")},
                        {"ModifyRevertDirection", tr("Inverti")}, {"ModifyLineGap", tr("Interrompi linea")},
                        {"ModifyExplodeText", tr("Esplodi testo")}, {"OrderTop", tr("Porta in primo piano")},
                        {"OrderBottom", tr("Porta in secondo piano")}, {"OrderRaise", tr("Porta sopra gli oggetti")},
                        {"OrderLower", tr("Porta sotto gli oggetti")}}, 7);
    }
    {
        Panel p = addPanel(home, tr("Annotazione"));
        bigButton(p, "DrawMText", tr("Testo"), textMenu);
        bigButton(p, "DimLinear", tr("Quota"));
        if (QToolButton* b = iconButton(p, "DimLinear", tr("Lineare"), dimMenu)) setupButton(b, {"DimLinear", tr("Lineare"), "DimLinearHor"});
        iconButton(p, "DimLeader", tr("Direttrice"));
        iconButton(p, "DimRegenerate", tr("Aggiorna quote"));
        expandPanel(p, {{"DimPickApply", tr("Applica stile di quota")}, {"DimModify", tr("Modifica quota")}}, 1);
    }
    {
        Panel p = addPanel(home, tr("Layer"));
        dockButton(p, "layer_dockwidget", tr("Proprietà\nlayer"), "LayerProps", true);
        m_widgetSlots.insert(tr("Layer"), p);
    }
    {
        Panel p = addPanel(home, tr("Blocco"));
        bigButton(p, "BlocksInsert", tr("Inserisci"));
        iconButton(p, "BlocksCreate", tr("Crea"));
        iconButton(p, "BlocksEdit", tr("Editor blocchi"));
        iconButton(p, "ModifyAttributes", tr("Edita attributo"));
        expandPanel(p, {{"BlocksAttributes", tr("Gestione attributi blocchi")}, {"BlocksSave", tr("Scrivi blocco su file")},
                        {"BlocksImport", tr("Importa blocco")}}, 5);
    }
    {
        Panel p = addPanel(home, tr("Proprietà"));
        bigButton(p, "PenApply", tr("Corrispondenza\ncon proprietà"));
        m_widgetSlots.insert(tr("Proprietà"), p);
    }
    {
        Panel p = addPanel(home, tr("Utilità"));
        bigButton(p, "InfoDist", tr("Misura"),
                  {{"InfoDist", tr("Distanza")}, {"InfoAngle", tr("Angolo")}, {"InfoArea", tr("Area")},
                   {"InfoTotalLength", tr("Lunghezza totale")}, {"InfoPoint", tr("Punto ID")}});
        iconButton(p, "SelectQuick", tr("Selezione rapida"));
        iconButton(p, "SelectAll", tr("Seleziona tutto"));
        iconButton(p, "InfoPoint", tr("Punto ID"));
    }
    {
        Panel p = addPanel(home, tr("Appunti"));
        bigButton(p, "EditPaste", tr("Incolla"),
                  {{"EditPaste", tr("Incolla")}, {"EditPasteTransform", tr("Incolla con trasformazione")}});
        iconButton(p, "EditCutQuick", tr("Taglia"));
        iconButton(p, "EditCopyQuick", tr("Copia"));
        iconButton(p, "EditCopy", tr("Copia base"));
    }
    // ---------------- Inserisci ----------------
    const int insert = addPage(tr("Inserisci"));
    {
        Panel p = addPanel(insert, tr("Blocco"));
        bigButton(p, "BlocksInsert", tr("Inserisci"));
        smallButton(p, "ModifyAttributes", tr("Edita attributo"));
        smallButton(p, "BlocksImport", tr("Importa blocco"));
    }
    {
        Panel p = addPanel(insert, tr("Definizione di un blocco"));
        bigButton(p, "BlocksCreate", tr("Crea\nBlocco"),
                  {{"BlocksCreate", tr("Crea blocco")}, {"BlocksSave", tr("Scrivi blocco")}});
        bigButton(p, "BlocksAttributes", tr("Gestisci\nAttributi"));
        bigButton(p, "BlocksEdit", tr("Editor\nblocchi"));
    }
    {
        Panel p = addPanel(insert, tr("Riferimento"));
        dockButton(p, "xref_dockwidget", tr("Riferimenti\nesterni"), "Xref", true);
        bigButton(p, "DrawImage", tr("Allega\nimmagine"));
    }
    // ---------------- Annota ----------------
    const int annotate = addPage(tr("Annota"));
    {
        Panel p = addPanel(annotate, tr("Testo"));
        bigButton(p, "DrawMText", tr("Testo\nmultilinea"),
                  {{"DrawMText", tr("Testo multilinea")}, {"DrawText", tr("Riga singola")}});
        smallButton(p, "DrawText", tr("Riga singola"));
        smallButton(p, "ModifyExplodeText", tr("Esplodi testo"));
    }
    {
        Panel p = addPanel(annotate, tr("Quote"));
        bigButton(p, "DimLinear", tr("Quota"));
        if (QToolButton* b = smallButton(p, "DimLinear", tr("Lineare"), dimMenu)) setupButton(b, {"DimLinear", tr("Lineare"), "DimLinearHor"});
        smallButton(p, "DimContinue", tr("Continua"),
                    {{"DimContinue", tr("Continua")}, {"DimBaseline", tr("Linea di base")}});
        smallButton(p, "DimRegenerate", tr("Aggiorna"));
        smallButton(p, "DimPickApply", tr("Applica stile"));
        smallButton(p, "DimModify", tr("Modifica quota"));
        smallButton(p, "DimLinearVer", tr("Verticale"));
    }
    {
        Panel p = addPanel(annotate, tr("Direttrici"));
        bigButton(p, "DimLeader", tr("Multidirettrice"));
    }
    // ---------------- Vista ----------------
    const int view = addPage(tr("Vista"));
    {
        Panel p = addPanel(view, tr("Navigazione"));
        bigButton(p, "ZoomAuto", tr("Estensioni"));
        bigButton(p, "ZoomWindow", tr("Finestra"));
        smallButton(p, "ZoomPrevious", tr("Precedente"));
        smallButton(p, "ZoomPan", tr("Pan"));
        smallButton(p, "ZoomRedraw", tr("Rigenera"));
        smallButton(p, "ZoomIn", tr("Avvicinamento"));
        smallButton(p, "ZoomOut", tr("Allontanamento"));
    }
    {
        Panel p = addPanel(view, tr("Viste con nome"));
        bigButton(p, "DrawPaperViewport", tr("Nuova\nfinestra"));
        bigButton(p, "ZoomViewSave", tr("Nuova\nvista"));
        smallButton(p, "ZoomViewRestore1", tr("Vista 1"));
        smallButton(p, "ZoomViewRestore2", tr("Vista 2"));
        smallButton(p, "ZoomViewRestore3", tr("Vista 3"));
    }
    {
        Panel p = addPanel(view, tr("Tavolozze"));
        dockButton(p, "property_sheet", tr("Proprietà"), "PropertyPalette", true);
        dockButton(p, "block_dockwidget", tr("Blocchi"), "BlockPalette", true);
        dockButton(p, "layer_dockwidget", tr("Gestore proprietà\nlayer"), "LayerProps", true);
        dockButton(p, "xref_dockwidget", tr("Riferimenti\nesterni"), "Xref", true);
    }
    {
        Panel p = addPanel(view, tr("Interfaccia"));
        smallButton(p, "ViewGrid", tr("Griglia"));
        smallButton(p, "ViewStatusBar", tr("Barra di stato"));
        smallButton(p, "ViewDraft", tr("Bozza"));
    }
    // ---------------- Gestisci ----------------
    const int manage = addPage(tr("Gestisci"));
    {
        Panel p = addPanel(manage, tr("Personalizzazione"));
        bigButton(p, "OptionsGeneral", tr("Opzioni"));
        bigButton(p, "OptionsDrawing", tr("Impostazioni\ndisegno"));
    }
    {
        Panel p = addPanel(manage, tr("Ordine di visualizzazione"));
        for (const Item& item : orderMenu) smallButton(p, item.action, item.label);
    }
    // ---------------- Output ----------------
    const int output = addPage(tr("Output"));
    {
        Panel p = addPanel(output, tr("Stampa"));
        bigButton(p, "FilePrint", tr("Stampa"));
        bigButton(p, "FilePrintPreview", tr("Anteprima"));
        bigButton(p, "FilePageSetup", tr("Imposta\npagina"));
    }
    {
        Panel p = addPanel(output, tr("Esporta in DWF/PDF"));
        bigButton(p, "FilePrintPDF", tr("Esporta\nPDF"));
        bigButton(p, "FileExport", tr("Esporta\nimmagine"));
    }
}

void LC_AcadRibbon::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    fitToWidth();
}

void LC_AcadRibbon::setComboWidth(const int extra) {
    for (const auto& [widget, base] : m_combos) {
        widget->setMinimumWidth(base + extra);
        widget->setMaximumWidth(base + extra);
        for (QComboBox* box : widget->findChildren<QComboBox*>()) box->setFixedWidth(base + extra - 2);
    }
}

void LC_AcadRibbon::fitToWidth() {
    const int available = width() - 8;
    if (available <= 0) return;
    for (int i = 0; i < m_corePages; ++i) {
        QWidget* page = pageWidget(i);
        auto* row = qobject_cast<QHBoxLayout*>(page->layout());
        if (row == nullptr) continue;
        QList<QFrame*> panels;
        for (int k = 0; k < row->count(); ++k) {
            if (auto* frame = qobject_cast<QFrame*>(row->itemAt(k)->widget())) panels << frame;
        }
        const auto smalls = page->findChildren<QToolButton*>(QStringLiteral("AcadRibbonSmall"));
        const auto icons = page->findChildren<QToolButton*>(QStringLiteral("AcadRibbonIcon"));
        QList<BigButton*> bigs;
        for (QToolButton* b : page->findChildren<QToolButton*>(QStringLiteral("AcadRibbonBig"))) {
            if (auto* big = dynamic_cast<BigButton*>(b)) bigs << big;
        }
        // Larghezza che serve davvero, ricalcolata dopo ogni prova.
        const auto needed = [page, row, &panels]() {
            for (QFrame* frame : panels) {
                frame->layout()->invalidate();
                frame->layout()->activate();
            }
            row->invalidate();
            row->activate();
            Q_UNUSED(page)
            return row->minimumSize().width();
        };
        // Misure di base.
        for (QToolButton* b : smalls) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        for (QToolButton* b : icons) b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        for (BigButton* b : bigs) b->setExtraWidth(0);
        for (QFrame* frame : panels) frame->setMinimumWidth(0);
        if (i == 0) setComboWidth(0);
        int used = needed();
        if (used > available) {
            // Non ci sta: solo icone, con il nome nel suggerimento.
            for (QToolButton* b : smalls) {
                b->setToolButtonStyle(Qt::ToolButtonIconOnly);
                b->setToolTip(b->text());
            }
            used = needed();
        } else {
            // C'e' spazio: un pannello alla volta, anche le icone prendono la scritta.
            for (QFrame* frame : panels) {
                QList<QToolButton*> own;
                for (QToolButton* b : icons) {
                    if (frame->isAncestorOf(b) && !b->property("_iconAlways").toBool() && !b->text().isEmpty()) own << b;
                }
                if (own.isEmpty()) continue;
                for (QToolButton* b : own) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                const int wider = needed();
                if (wider <= available) {
                    used = wider;
                } else {
                    for (QToolButton* b : own) b->setToolButtonStyle(Qt::ToolButtonIconOnly);
                }
            }
            used = needed();
            // Poi i menu a tendina e i pulsanti grandi.
            if (i == 0 && !m_combos.isEmpty()) {
                const int extra = qBound(0, (available - used) / 3 / int(m_combos.size()), 90);
                setComboWidth(extra);
                used = needed();
            }
            if (!bigs.isEmpty()) {
                const int extra = qBound(0, (available - used) / 2 / int(bigs.size()), 20);
                for (BigButton* b : bigs) b->setExtraWidth(extra);
                used = needed();
            }
        }
        // Quel che resta si divide fra i pannelli, in proporzione; le schede con
        // pochi comandi non si stirano oltre un terzo.
        const int target = qMax(used, qMin(available, used * 4 / 3));
        for (QFrame* frame : panels) {
            const int base = frame->layout()->totalMinimumSize().width();
            const int share = used > 0 ? int(qint64(target - used) * base / used) : 0;
            frame->setMinimumWidth(base + qMax(0, share));
        }
        needed();
    }
}
