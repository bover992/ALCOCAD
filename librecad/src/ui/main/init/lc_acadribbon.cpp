/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadribbon.h"
#include <QResizeEvent>

#include <QAction>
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

#include "lc_actiongroupmanager.h"

namespace {
constexpr int BIG_ICON = 36;
constexpr int SMALL_ICON = 20;
constexpr int SMALL_ROWS = 3;
}

LC_AcadRibbon::LC_AcadRibbon(LC_ActionGroupManager* agm, QWidget* parent)
    : QWidget(parent), m_agm(agm) {
    setObjectName("AcadRibbon");
    setAttribute(Qt::WA_StyledBackground, true);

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

    build();
    // Altezza fissa pari alla scheda più alta, più lo spazio per la barra di scorrimento.
    int height = 0;
    for (int i = 0; i < m_pages->count(); ++i) {
        height = qMax(height, pageWidget(i)->sizeHint().height());
    }
    m_pages->setFixedHeight(height + 14);
    m_tabs->setCurrentIndex(0);
}

int LC_AcadRibbon::addPage(const QString& title) {
    // Ogni scheda scorre in orizzontale se lo schermo è stretto: i pulsanti non
    // vengono mai schiacciati né le scritte troncate.
    auto* scroll = new QScrollArea(m_pages);
    scroll->setObjectName("AcadRibbonScroll");
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->horizontalScrollBar()->setFixedHeight(8);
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

    auto* label = new QLabel(title, panel.frame);
    label->setObjectName("AcadRibbonPanelTitle");
    label->setAlignment(Qt::AlignCenter);
    v->addWidget(label);

    // Prima dello stretch finale.
    row->insertWidget(row->count() - 1, panel.frame);
    return panel;
}

QToolButton* LC_AcadRibbon::makeButton(QWidget* parent, const QString& actionName, const QString& label,
                                       const QStringList& more) {
    QAction* action = m_agm->getActionByName(actionName);
    if (action == nullptr) {
        return nullptr;
    }
    auto* button = new QToolButton(parent);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    QString tip = action->toolTip();
    if (tip.isEmpty()) {
        tip = action->text();
    }
    button->setToolTip(tip.remove('&'));
    bool hasMenu = false;
    for (const QString& name : more) {
        // ALCOCAD: l'azione principale non va ripetuta nel menu: aggiunta due
        // volte allo stesso pulsante, il clic la accende e la spegne subito
        // (il comando Cerchio non partiva).
        if (name == actionName) {
            continue;
        }
        if (QAction* extra = m_agm->getActionByName(name)) {
            button->addAction(extra);
            hasMenu = true;
        }
    }
    if (hasMenu) {
        button->setPopupMode(QToolButton::MenuButtonPopup);
    }
    // Etichetta corta in italiano: AutoCAD mostra "Linea", non "Linea da 2 punti".
    button->setText(label);
    // QToolButton riprende il testo dell'azione quando questa cambia: la
    // scritta del pulsante resta quella breve.
    QObject::connect(action, &QAction::changed, button, [button, label]() {
        if (button->text() != label) {
            button->setText(label);
        }
    });
    return button;
}

QToolButton* LC_AcadRibbon::bigButton(Panel& panel, const QString& actionName, const QString& label,
                                      const QStringList& more) {
    QToolButton* button = makeButton(panel.frame, actionName, label, more);
    if (button == nullptr) {
        return nullptr;
    }
    button->setObjectName("AcadRibbonBig");
    button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    button->setIconSize(QSize(BIG_ICON, BIG_ICON));
    // Minimum: mai più stretto della larghezza naturale, così le etichette non si sovrappongono.
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);
    // Spazio per la scritta intera più la freccia del menu, se c'è.
    // Etichette su due righe come AutoCAD ("Proprietà\nlayer"): conta la riga più lunga.
    int textWidth = 0;
    for (const QString& line : label.split(QLatin1Char('\n'))) {
        textWidth = qMax(textWidth, button->fontMetrics().horizontalAdvance(line));
    }
    textWidth += 10;
    const int arrow = button->popupMode() == QToolButton::MenuButtonPopup ? 12 : 0;
    button->setMinimumWidth(qMax(46, textWidth + arrow));
    // I pulsanti grandi stanno prima della griglia dei piccoli.
    panel.content->insertWidget(panel.content->count() - 1, button);
    return button;
}

QToolButton* LC_AcadRibbon::smallButton(Panel& panel, const QString& actionName, const QString& label,
                                        const QStringList& more) {
    QToolButton* button = makeButton(panel.frame, actionName, label, more);
    if (button == nullptr) {
        return nullptr;
    }
    button->setObjectName("AcadRibbonSmall");
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIconSize(QSize(SMALL_ICON, SMALL_ICON));
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    const int row = panel.smallCount % SMALL_ROWS;
    const int col = panel.smallCount / SMALL_ROWS;
    panel.small->addWidget(button, row, col);
    ++panel.smallCount;
    return button;
}

QToolButton* LC_AcadRibbon::iconButton(Panel& panel, const QString& actionName, const QString& label,
                                       const QStringList& more) {
    QToolButton* button = smallButton(panel, actionName, label, more);
    if (button != nullptr) {
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setToolTip(label);
        button->setObjectName("AcadRibbonIcon");
    }
    return button;
}

void LC_AcadRibbon::addWidgetPanel(const int page, const QString& title, QWidget* widget) {
    if (widget == nullptr) {
        return;
    }
    Panel panel = m_widgetSlots.contains(title) ? m_widgetSlots.value(title) : addPanel(page, title);
    widget->setParent(panel.frame);
    // Il menu a tendina dei layer deve restare leggibile, come in AutoCAD.
    widget->setMinimumWidth(qMin(qMax(widget->sizeHint().width(), 150), 180));
    panel.content->insertWidget(panel.content->count() - 1, widget);
    widget->show();
}

void LC_AcadRibbon::build() {
    // ---------------- Inizio ----------------
    // Disposizione della scheda Inizio di AutoCAD: pochi pulsanti grandi, i
    // comandi principali con la scritta e gli altri solo come icona.
    const int home = addPage(tr("Inizio"));
    {
        Panel p = addPanel(home, tr("Disegna"));
        bigButton(p, "DrawLine", tr("Linea"), {"DrawLineAngle", "DrawLineHorizontal", "DrawLineVertical",
                                                "DrawLineParallel", "DrawLineBisector", "DrawLineTangent1",
                                                "DrawLineTangent2"});
        bigButton(p, "DrawPolyline", tr("Polilinea"));
        bigButton(p, "DrawCircle", tr("Cerchio"), {"DrawCircle", "DrawCircleCR", "DrawCircle2PR", "DrawCircle2P", "DrawCircle3P",
                                                     "DrawCircleTan2", "DrawCircleTan3"});
        bigButton(p, "DrawArc3P", tr("Arco"), {"DrawArc3P", "DrawArc", "DrawArcTangential", "DrawArc2PRadius",
                                               "DrawArc2PAngle", "DrawArc2PHeight", "DrawArc2PLength"});
        iconButton(p, "DrawLineRectangle", tr("Rettangolo"), {"DrawLineRectangle", "DrawLineRectangle1Point",
                                                              "DrawLineRectangle2Points", "DrawLineRectangle3Points"});
        iconButton(p, "DrawEllipseAxis", tr("Ellisse"), {"DrawEllipseAxis", "DrawEllipseFociPoint", "DrawEllipse4Points",
                                                         "DrawEllipseCenter3Points", "DrawEllipseInscribe"});
        iconButton(p, "DrawHatch", tr("Tratteggio"));
        iconButton(p, "DrawLinePolygonCenCor", tr("Poligono"), {"DrawLinePolygonCenCor", "DrawLinePolygonCenTan",
                                                                "DrawLinePolygonSideSide", "DrawLinePolygonCorCor"});
        iconButton(p, "DrawSpline", tr("Spline"), {"DrawSpline", "DrawSplinePoints"});
        iconButton(p, "DrawPoint", tr("Punto"), {"DrawPoint", "DrawSliceDivideLine", "DrawSliceDivideCircle"});
    }
    {
        Panel p = addPanel(home, tr("Modifica"));
        smallButton(p, "ModifyMove", tr("Sposta"));
        smallButton(p, "ModifyCopyAcad", tr("Copia"));
        smallButton(p, "ModifyStretch", tr("Stira"));
        smallButton(p, "ModifyRotate", tr("Ruota"));
        smallButton(p, "ModifyMirror", tr("Specchio"));
        smallButton(p, "ModifyScale", tr("Scala"));
        smallButton(p, "ModifyTrim", tr("Taglia"), {"ModifyTrim", "ModifyTrim2", "ModifyTrimBatch"});
        smallButton(p, "ModifyRound", tr("Raccordo"), {"ModifyRound", "ModifyBevel"});
        smallButton(p, "ModifyOffset", tr("Offset"));
        iconButton(p, "ModifyDelete", tr("Cancella"));
        iconButton(p, "BlocksExplode", tr("Esplodi"), {"BlocksExplode", "ModifyExplodeText"});
        iconButton(p, "ModifyTrimAmount", tr("Allunga"));
        iconButton(p, "ModifyCut", tr("Spezza"), {"ModifyCut", "ModifyBreakDivide", "ModifyLineGap"});
        iconButton(p, "PolylineSegment", tr("Unisci"), {"PolylineSegment", "ModifyLineJoin"});
        iconButton(p, "ModifyAlign", tr("Allinea"), {"ModifyAlign", "ModifyAlignOne", "ModifyAlignRef"});
    }
    {
        Panel p = addPanel(home, tr("Annotazione"));
        bigButton(p, "DrawMText", tr("Testo"), {"DrawMText", "DrawText"});
        bigButton(p, "DimLinear", tr("Quota"), {"DimLinear", "DimAligned", "DimAngular", "DimRadial",
                                                "DimDiametric", "DimArc", "DimOrdinate", "DimBaseline", "DimContinue"});
        iconButton(p, "DimLeader", tr("Direttrice"));
        iconButton(p, "DimRegenerate", tr("Aggiorna quote"));
    }
    // Layer: il menu a tendina dei layer arriva da LC_ToolbarFactory.
    {
        Panel p = addPanel(home, tr("Layer"));
        bigButton(p, "LayersEdit", tr("Proprietà\nlayer"));
        m_widgetSlots.insert(QStringLiteral("Layer"), p);
    }
    {
        Panel p = addPanel(home, tr("Blocco"));
        bigButton(p, "BlocksInsert", tr("Inserisci"));
        iconButton(p, "BlocksCreate", tr("Crea blocco"));
        iconButton(p, "BlocksEdit", tr("Modifica blocco"));
        iconButton(p, "ModifyAttributes", tr("Modifica attributi"));
    }
    {
        Panel p = addPanel(home, tr("Proprietà"));
        bigButton(p, "PenApply", tr("Corrispondenza\nproprietà"));
        m_widgetSlots.insert(tr("Proprietà oggetto"), p);
    }
    {
        Panel p = addPanel(home, tr("Utilità"));
        bigButton(p, "InfoDist", tr("Misura"), {"InfoDist", "InfoAngle", "InfoArea"});
    }
    {
        Panel p = addPanel(home, tr("Appunti"));
        bigButton(p, "EditPaste", tr("Incolla"), {"EditPaste", "EditPasteTransform"});
        iconButton(p, "EditCopy", tr("Copia negli appunti"));
        iconButton(p, "EditCut", tr("Taglia negli appunti"));
    }
    // ---------------- Inserisci ----------------
    const int insert = addPage(tr("Inserisci"));
    {
        Panel p = addPanel(insert, tr("Blocco"));
        bigButton(p, "BlocksInsert", tr("Inserisci"));
        bigButton(p, "BlocksCreate", tr("Crea blocco"));
        smallButton(p, "BlocksEdit", tr("Modifica"));
        smallButton(p, "BlocksSave", tr("Salva su file"));
        smallButton(p, "BlocksImport", tr("Importa"));
    }
    {
        Panel p = addPanel(insert, tr("Riferimento"));
        bigButton(p, "DrawImage", tr("Immagine"));
    }

    // ---------------- Annota ----------------
    const int annotate = addPage(tr("Annota"));
    {
        Panel p = addPanel(annotate, tr("Testo"));
        bigButton(p, "DrawMText", tr("Testo multiplo"));
        bigButton(p, "DrawText", tr("Testo singolo"));
    }
    {
        Panel p = addPanel(annotate, tr("Quote"));
        bigButton(p, "DimLinear", tr("Lineare"));
        bigButton(p, "DimAligned", tr("Allineata"));
        smallButton(p, "DimAngular", tr("Angolare"));
        smallButton(p, "DimRadial", tr("Raggio"));
        smallButton(p, "DimDiametric", tr("Diametro"));
        smallButton(p, "DimArc", tr("Lunghezza arco"));
        smallButton(p, "DimOrdinate", tr("Coordinata"));
        smallButton(p, "DimBaseline", tr("Linea base"));
        smallButton(p, "DimContinue", tr("Continua"));
        smallButton(p, "DimLeader", tr("Direttrice"));
        smallButton(p, "DimRegenerate", tr("Aggiorna"));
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
        smallButton(p, "ZoomIn", tr("Zoom +"));
        smallButton(p, "ZoomOut", tr("Zoom −"));
    }
    {
        Panel p = addPanel(view, tr("Viste"));
        bigButton(p, "ZoomViewSave", tr("Salva vista"));
        smallButton(p, "ZoomViewRestore1", tr("Vista 1"));
        smallButton(p, "ZoomViewRestore2", tr("Vista 2"));
        smallButton(p, "ZoomViewRestore3", tr("Vista 3"));
    }
    {
        Panel p = addPanel(view, tr("Visualizza"));
        smallButton(p, "ViewGrid", tr("Griglia"));
        smallButton(p, "ViewDraft", tr("Bozza"));
        smallButton(p, "ViewAntialiasing", tr("Antialiasing"));
    }

    {
        Panel p = addPanel(view, tr("Utilità"));
        bigButton(p, "InfoDist", tr("Misura"), {"InfoDist", "InfoDist2", "InfoDist3", "InfoAngle",
                                                "InfoArea", "InfoTotalLength", "InfoPoint"});
        smallButton(p, "SelectAll", tr("Seleziona tutto"));
        smallButton(p, "SelectQuick", tr("Selezione rapida"));
        smallButton(p, "SelectInvert", tr("Inverti selezione"));
    }
    // ---------------- Output ----------------
    const int output = addPage(tr("Output"));
    {
        Panel p = addPanel(output, tr("Stampa"));
        bigButton(p, "FilePrint", tr("Stampa"));
        bigButton(p, "FilePrintPreview", tr("Anteprima"));
        bigButton(p, "FilePrintPDF", tr("Esporta PDF"));
    }
    {
        Panel p = addPanel(output, tr("Esporta"));
        bigButton(p, "FileExport", tr("Esporta immagine"));
    }
}

void LC_AcadRibbon::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    fitToWidth();
}

void LC_AcadRibbon::fitToWidth() {
    const int available = width() - 8;
    for (int i = 0; i < m_pages->count(); ++i) {
        QWidget* page = pageWidget(i);
        const auto smalls = page->findChildren<QToolButton*>(QStringLiteral("AcadRibbonSmall"));
        // Prima con le scritte; se non ci sta, solo icone (con il nome nel suggerimento).
        for (QToolButton* b : smalls) b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        page->adjustSize();
        if (page->layout() != nullptr && page->layout()->minimumSize().width() > available) {
            for (QToolButton* b : smalls) {
                b->setToolButtonStyle(Qt::ToolButtonIconOnly);
                b->setToolTip(b->text());
            }
        }
    }
}
