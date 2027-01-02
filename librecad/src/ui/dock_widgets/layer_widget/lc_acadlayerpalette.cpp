/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadlayerpalette.h"

#include <QAbstractTableModel>
#include <QCheckBox>
#include <QCollator>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "lc_acadicons.h"
#include "lc_acadpickers.h"
#include "lc_linetypelist.h"
#include "lc_viewportlayers.h"
#include "qg_graphicview.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_layer.h"
#include "rs_layerlist.h"
#include "rs_settings.h"

namespace {
enum Column { ColState, ColName, ColOn, ColFreeze, ColLock, ColPrint, ColColor, ColLineType, ColWidth, ColVpFreeze, ColCount };

/** LibreCAD ha un solo "nascosto"; come lo salva il file distingue spento e congelato. */
bool isOff(const RS_Layer* l) { return l->isFrozen() && l->getHiddenAs() != RS_Layer::HiddenAs::Frozen; }
bool isCold(const RS_Layer* l) { return l->isFrozen() && l->getHiddenAs() != RS_Layer::HiddenAs::Off; }
}

class LC_AcadLayerModel : public QAbstractTableModel {
public:
    explicit LC_AcadLayerModel(LC_AcadLayerPalette* palette) : QAbstractTableModel(palette), m_palette(palette) {}

    QList<RS_Layer*> layers;
    QSet<const RS_Layer*> used;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(layers.size()); }
    int columnCount(const QModelIndex& = {}) const override { return ColCount; }
    RS_Layer* at(const int row) const { return layers.value(row, nullptr); }

    void setLayers(const QList<RS_Layer*>& list) {
        if (list == layers) {
            if (!layers.isEmpty()) emit dataChanged(index(0, 0), index(int(layers.size()) - 1, ColCount - 1));
            return;
        }
        beginResetModel();
        layers = list;
        endResetModel();
    }

    Qt::ItemFlags flags(const QModelIndex& index) const override {
        Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (index.column() == ColName && at(index.row()) != nullptr && at(index.row())->getName() != "0") f |= Qt::ItemIsEditable;
        return f;
    }

    QVariant headerData(const int section, const Qt::Orientation orientation, const int role) const override {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        static const QStringList titles{LC_AcadLayerPalette::tr("Stato"), LC_AcadLayerPalette::tr("Nome"), LC_AcadLayerPalette::tr("On"),
                                        LC_AcadLayerPalette::tr("Congela"), LC_AcadLayerPalette::tr("Blocca"),
                                        LC_AcadLayerPalette::tr("Stampa"), LC_AcadLayerPalette::tr("Colore"),
                                        LC_AcadLayerPalette::tr("Tipo di linea"), LC_AcadLayerPalette::tr("Spessore di linea"),
                                        LC_AcadLayerPalette::tr("Congela finestra")};
        return titles.value(section);
    }

    QVariant data(const QModelIndex& index, const int role) const override {
        const RS_Layer* l = at(index.row());
        if (l == nullptr) return {};
        const RS_Pen pen = l->getPen();
        if (role == Qt::DisplayRole || role == Qt::EditRole) {
            switch (index.column()) {
                case ColName: return l->getName();
                case ColColor: return lc_acad::colorName(pen.getColor());
                case ColLineType: return pen.getLineTypeName();
                case ColWidth: return lc_acad::lineWidthName(pen.getWidth());
                default: return {};
            }
        }
        if (role == Qt::DecorationRole) {
            switch (index.column()) {
                case ColState:
                    return lc_acad::icon(isCurrent(l) ? "LayCurrent" : used.contains(l) ? "LayUsed" : "LayUnused");
                case ColOn: return lc_acad::icon(isOff(l) ? "LayOff" : "LayOn");
                case ColFreeze: return lc_acad::icon(isCold(l) ? "LayFreeze" : "LayThaw");
                case ColVpFreeze: {
                    const LC_ViewportEntity* v = m_palette->viewport();
                    return v != nullptr ? QVariant(lc_acad::icon(lc_acad::frozenIn(*v, l->getName()) ? "LayFreeze" : "LayThaw")) : QVariant();
                }
                case ColLock: return lc_acad::icon(l->isLocked() ? "LayLock" : "LayUnlock");
                case ColPrint: return lc_acad::icon(l->isPrint() ? "LayPrint" : "LayNoPrint");
                case ColColor: {
                    QPixmap pm(12, 12);
                    pm.fill(lc_acad::colorName(pen.getColor()) == "bianco" ? QColor(Qt::white) : pen.getColor().toQColor());
                    QPainter p(&pm);
                    p.setPen(QColor(0x20, 0x20, 0x20));
                    p.drawRect(0, 0, 11, 11);
                    return pm;
                }
                default: return {};
            }
        }
        if (role == Qt::ToolTipRole && index.column() == ColVpFreeze) {
            return m_palette->viewport() != nullptr ? LC_AcadLayerPalette::tr("Congela il layer solo nella finestra attiva o selezionata")
                                                    : LC_AcadLayerPalette::tr("Seleziona una finestra o fai doppio clic al suo interno");
        }
        if (role == Qt::ToolTipRole && index.column() == ColState) {
            return isCurrent(l) ? LC_AcadLayerPalette::tr("Layer corrente")
                                : used.contains(l) ? LC_AcadLayerPalette::tr("Layer in uso") : LC_AcadLayerPalette::tr("Layer non utilizzato");
        }
        // Chiave di ordinamento.
        if (role == Qt::UserRole) {
            switch (index.column()) {
                case ColState: return isCurrent(l) ? 0 : used.contains(l) ? 1 : 2;
                case ColOn: return int(isOff(l));
                case ColFreeze: return int(isCold(l));
                case ColVpFreeze: {
                    const LC_ViewportEntity* v = m_palette->viewport();
                    return int(v != nullptr && lc_acad::frozenIn(*v, l->getName()));
                }
                case ColLock: return int(l->isLocked());
                case ColPrint: return int(!l->isPrint());
                case ColWidth: return int(pen.getWidth());
                default: return data(index, Qt::DisplayRole);
            }
        }
        return {};
    }

    bool setData(const QModelIndex& index, const QVariant& value, const int role) override {
        if (role != Qt::EditRole || index.column() != ColName) return false;
        m_palette->rename(at(index.row()), value.toString().trimmed());
        return true;
    }

private:
    LC_AcadLayerPalette* m_palette;
    bool isCurrent(const RS_Layer* l) const { return m_palette->m_layers != nullptr && m_palette->m_layers->getActive() == l; }
};

class LC_AcadLayerFilter : public QSortFilterProxyModel {
public:
    explicit LC_AcadLayerFilter(LC_AcadLayerModel* model) : QSortFilterProxyModel(model), m_layers(model) {
        setSourceModel(model);
        m_collator.setNumericMode(true);
        m_collator.setCaseSensitivity(Qt::CaseInsensitive);
    }
    QString text;
    bool usedOnly{false};
    QString xref;  ///< "*" = tutti i layer degli XRIF
    bool invert{false};
    void refresh() { invalidate(); }

protected:
    bool filterAcceptsRow(const int row, const QModelIndex&) const override {
        const RS_Layer* l = m_layers->at(row);
        if (l == nullptr) return false;
        if (!xref.isEmpty()) {
            const bool mine = xref == "*" ? l->getName().contains('|') : l->getName().startsWith(xref + '|', Qt::CaseInsensitive);
            if (mine == invert) return false;
        }
        if (!text.isEmpty()) {
            const QString pattern = text.contains('*') || text.contains('?') ? text : '*' + text + '*';
            if (!QRegularExpression::fromWildcard(pattern, Qt::CaseInsensitive).match(l->getName()).hasMatch()) return false;
        }
        return !usedOnly || (m_layers->used.contains(l) != invert);
    }
    bool lessThan(const QModelIndex& a, const QModelIndex& b) const override {
        const QVariant x = a.data(Qt::UserRole), y = b.data(Qt::UserRole);
        if (x.typeId() == QMetaType::Int && x != y) return x.toInt() < y.toInt();
        if (x.typeId() == QMetaType::QString) {
            const int c = m_collator.compare(x.toString(), y.toString());
            if (c != 0) return c < 0;
        }
        return m_collator.compare(m_layers->at(a.row())->getName(), m_layers->at(b.row())->getName()) < 0;
    }

private:
    LC_AcadLayerModel* m_layers;
    QCollator m_collator;
};

LC_AcadLayerPalette::LC_AcadLayerPalette(QWidget* parent) : QWidget(parent) {
    setObjectName("AcadLayerPalette");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(4, 4, 4, 2);
    column->setSpacing(3);

    auto* top = new QHBoxLayout();
    m_current = new QLabel(this);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Cerca layer"));
    m_search->setClearButtonEnabled(true);
    m_search->setMaximumWidth(150);
    top->addWidget(m_current, 1);
    top->addWidget(m_search);
    column->addLayout(top);

    const auto button = [this](QHBoxLayout* row, const char* icon, const QString& tip, auto slot) {
        auto* b = new QToolButton(this);
        b->setIcon(lc_acad::icon(QString::fromLatin1(icon)));
        b->setIconSize(QSize(18, 18));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, this, slot);
        row->addWidget(b);
        return b;
    };
    auto* bar = new QHBoxLayout();
    bar->setSpacing(1);
    auto* side = button(bar, "SelectLayer", tr("Mostra o nascondi i filtri"), [this]() { showSide(m_side->isHidden()); });
    side->setIcon(lc_acad::icon("LayerPalette"));
    bar->addStretch(1);
    button(bar, "LayNew", tr("Nuovo layer (Alt+N)"), [this]() { newLayer(); })->setShortcut(QKeySequence(Qt::ALT | Qt::Key_N));
    button(bar, "LayersRemove", tr("Elimina layer (Alt+D)"), [this]() { removeLayers(); })->setShortcut(QKeySequence(Qt::ALT | Qt::Key_D));
    button(bar, "LaySetCurrent", tr("Rendi corrente (Alt+C)"), [this]() {
        makeCurrent(m_model->at(m_filter->mapToSource(m_table->currentIndex()).row()));
    })->setShortcut(QKeySequence(Qt::ALT | Qt::Key_C));
    bar->addSpacing(12);
    button(bar, "ZoomRedraw", tr("Aggiorna"), [this]() { updateUsed(); reload(); });
    column->addLayout(bar);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_side = new QWidget(m_splitter);
    auto* sideColumn = new QVBoxLayout(m_side);
    sideColumn->setContentsMargins(0, 0, 0, 0);
    sideColumn->setSpacing(2);
    m_tree = new QTreeWidget(m_side);
    m_tree->setHeaderLabel(tr("Filtri"));
    m_tree->setFocusPolicy(Qt::NoFocus);
    auto* all = new QTreeWidgetItem(m_tree, {tr("Tutti")});
    all->setIcon(0, lc_acad::icon("LayerPalette"));
    auto* inUse = new QTreeWidgetItem(all, {tr("Layer in uso")});
    inUse->setIcon(0, lc_acad::icon("LayUsed"));
    m_xrefFilters = new QTreeWidgetItem(all, {tr("XRIF")});
    m_xrefFilters->setIcon(0, lc_acad::icon("Xref"));
    m_xrefFilters->setHidden(true);
    all->setExpanded(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &LC_AcadLayerPalette::showFilterMenu);
    m_tree->setCurrentItem(all);
    m_invert = new QCheckBox(tr("Inverti filtro"), m_side);
    sideColumn->addWidget(m_tree, 1);
    sideColumn->addWidget(m_invert);

    m_model = new LC_AcadLayerModel(this);
    m_filter = new LC_AcadLayerFilter(m_model);
    m_table = new QTableView(m_splitter);
    m_table->setObjectName("AcadLayerTable");
    m_table->setModel(m_filter);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setIconSize(QSize(15, 15));
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(20);
    m_table->verticalHeader()->setMinimumSectionSize(18);
    m_table->horizontalHeader()->setMinimumSectionSize(22);
    m_table->horizontalHeader()->setSectionsMovable(true);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(ColName, Qt::AscendingOrder);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    const int widths[ColCount] = {28, 104, 26, 26, 26, 26, 70, 92, 78, 60};
    for (int i = 0; i < ColCount; ++i) m_table->setColumnWidth(i, widths[i]);
    const QByteArray state = QByteArray::fromBase64(LC_GET_ONE_STR("AcadLayers", "Header2", "").toLatin1());
    if (!state.isEmpty()) m_table->horizontalHeader()->restoreState(state);
    const auto saveHeader = [this]() {
        LC_SET_ONE("AcadLayers", "Header2", QString::fromLatin1(m_table->horizontalHeader()->saveState().toBase64()));
    };
    connect(m_table->horizontalHeader(), &QHeaderView::sectionResized, this, saveHeader);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionMoved, this, saveHeader);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({120, 400});
    column->addWidget(m_splitter, 1);
    m_count = new QLabel(this);
    column->addWidget(m_count);
    showSide(LC_GET_ONE_BOOL("AcadLayers", "Side", false));

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_filter->text = t.trimmed();
        m_filter->refresh();
        updateCount();
    });
    connect(m_invert, &QCheckBox::toggled, this, [this](const bool on) {
        m_filter->invert = on;
        m_filter->refresh();
        updateCount();
    });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this, inUse](QTreeWidgetItem* item) {
        updateUsed();
        m_filter->usedOnly = item == inUse;
        m_filter->xref = item == m_xrefFilters ? QStringLiteral("*") : item != nullptr && item->parent() == m_xrefFilters ? item->text(0) : QString();
        m_filter->refresh();
        updateCount();
    });
    connect(m_table, &QTableView::clicked, this, [this](const QModelIndex& i) { onClicked(m_filter->mapToSource(i)); });
    connect(m_table, &QTableView::doubleClicked, this, [this](const QModelIndex& i) { onDoubleClicked(m_filter->mapToSource(i)); });
    connect(m_table, &QTableView::customContextMenuRequested, this, &LC_AcadLayerPalette::showMenu);
    auto* watch = new QTimer(this);
    connect(watch, &QTimer::timeout, this, &LC_AcadLayerPalette::watchViewport);
    watch->start(300);
    m_table->setColumnHidden(ColVpFreeze, true);
    reload();
}

LC_AcadLayerPalette::~LC_AcadLayerPalette() {
    if (m_layers != nullptr) m_layers->removeListener(this);
}

void LC_AcadLayerPalette::showSide(const bool on) {
    m_side->setVisible(on);
    LC_SET_ONE("AcadLayers", "Side", on);
}

const LC_ViewportEntity* LC_AcadLayerPalette::viewport() const {
    const auto* view = dynamic_cast<const QG_GraphicView*>(m_view);
    return view != nullptr ? view->currentPaperViewport() : nullptr;
}

void LC_AcadLayerPalette::changeViewport(const std::function<void(LC_ViewportEntity*)>& change) {
    auto* view = dynamic_cast<QG_GraphicView*>(m_view);
    if (view == nullptr || viewport() == nullptr) {
        message(tr("Selezionare una finestra del layout, o fare doppio clic al suo interno."));
        return;
    }
    view->modifyPaperViewports(change);
    view->redraw(RS2::RedrawAll);
    watchViewport();
}

void LC_AcadLayerPalette::watchViewport() {
    if (!isVisible()) return;
    const bool layout = m_graphic != nullptr && m_graphic->displayedLayoutHandle() != 0;
    if (m_table->isColumnHidden(ColVpFreeze) == layout) m_table->setColumnHidden(ColVpFreeze, !layout);
    const LC_ViewportEntity* v = viewport();
    const QString state = v != nullptr ? QStringLiteral("%1;%2").arg(v->getId()).arg(v->frozenLayers().join(',')) : QString();
    if (state != m_viewportState) {
        m_viewportState = state;
        if (m_model->rowCount() > 0) emit m_model->dataChanged(m_model->index(0, ColVpFreeze), m_model->index(m_model->rowCount() - 1, ColVpFreeze));
    }
    updateXrefFilters();
}

void LC_AcadLayerPalette::updateXrefFilters() {
    const QStringList names = m_graphic != nullptr ? lc_acad::xrefNames(*m_graphic) : QStringList();
    if (names == m_xrefs) return;
    m_xrefs = names;
    if (QTreeWidgetItem* now = m_tree->currentItem(); now == m_xrefFilters || (now != nullptr && now->parent() == m_xrefFilters)) {
        m_tree->setCurrentItem(m_tree->topLevelItem(0));
    }
    qDeleteAll(m_xrefFilters->takeChildren());
    for (const QString& name : names) new QTreeWidgetItem(m_xrefFilters, {name});
    m_xrefFilters->setHidden(names.isEmpty());
    m_xrefFilters->setExpanded(true);
}

void LC_AcadLayerPalette::showFilterMenu(const QPoint& pos) {
    const QTreeWidgetItem* item = m_tree->itemAt(pos);
    if (item == nullptr || m_graphic == nullptr || item->parent() != m_xrefFilters) return;
    const QStringList layers = lc_acad::xrefLayers(*m_graphic, item->text(0));
    QMenu menu(this);
    QMenu* window = menu.addMenu(tr("Congela finestra"));
    window->setEnabled(viewport() != nullptr);
    connect(window->addAction(tr("Congela")), &QAction::triggered, this, [this, layers]() {
        changeViewport([&layers](LC_ViewportEntity* v) { lc_acad::freezeIn(*v, layers, true); });
    });
    connect(window->addAction(tr("Scongela")), &QAction::triggered, this, [this, layers]() {
        changeViewport([&layers](LC_ViewportEntity* v) { lc_acad::freezeIn(*v, layers, false); });
    });
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void LC_AcadLayerPalette::setGraphicView(RS_GraphicView* view) {
    if (m_layers != nullptr) m_layers->removeListener(this);
    m_view = view;
    m_graphic = view != nullptr ? view->getGraphic(true) : nullptr;
    m_layers = m_graphic != nullptr ? m_graphic->getLayerList() : nullptr;
    if (m_layers != nullptr) m_layers->addListener(this);
    updateUsed();
    reload();
}

void LC_AcadLayerPalette::layerListDestroyed() {
    m_layers = nullptr;
    m_graphic = nullptr;
    m_view = nullptr;
    clearModel();
}

void LC_AcadLayerPalette::clearModel() {
    m_model->used.clear();
    m_model->setLayers({});
    updateCount();
}

void LC_AcadLayerPalette::scheduleReload() {
    // Molti layer cambiano insieme (apertura di un file): un solo aggiornamento.
    if (m_pending) return;
    m_pending = true;
    QTimer::singleShot(0, this, [this]() {
        m_pending = false;
        reload();
    });
}

void LC_AcadLayerPalette::reload() {
    QList<RS_Layer*> list;
    if (m_layers != nullptr) {
        for (RS_Layer* l : *m_layers) {
            if (l != nullptr && l->getName() != QLatin1String("ByBlock")) list << l;
        }
    }
    const bool grown = list != m_model->layers;
    m_model->setLayers(list);
    if (grown) updateUsed();
    const RS_Layer* active = m_layers != nullptr ? m_layers->getActive() : nullptr;
    m_current->setText(active != nullptr ? tr("Layer corrente: %1").arg(active->getName()) : QString());
    m_current->setToolTip(m_current->text());
    updateCount();
}

void LC_AcadLayerPalette::updateUsed() {
    QSet<const RS_Layer*> used;
    if (m_graphic != nullptr && m_layers != nullptr) {
        const auto collect = [&used](const RS_EntityContainer* container) {
            for (const RS_Entity* e : *container) {
                if (e != nullptr && !e->isDeleted()) used.insert(e->getLayer(false));
            }
        };
        collect(m_graphic);
        // In un layout il disegno mostrato e' il foglio: contano anche il modello e gli altri fogli.
        if (const RS_EntityContainer* model = m_graphic->modelSpaceEntities(); model != nullptr && model != m_graphic) collect(model);
        for (const auto& layout : m_graphic->layouts()) {
            if (const LC_PaperSpace* paper = m_graphic->paperSpaceOfLayout(layout.handle)) collect(paper->entities());
        }
        if (const RS_BlockList* blocks = m_graphic->getBlockList()) {
            for (int i = 0; i < blocks->count(); ++i) collect(blocks->at(i));
        }
    }
    if (used == m_model->used) return;
    m_model->used = used;
    if (m_model->rowCount() > 0) emit m_model->dataChanged(m_model->index(0, 0), m_model->index(m_model->rowCount() - 1, 0));
}

void LC_AcadLayerPalette::updateCount() {
    m_count->setText(tr("%1: %2 layer visualizzato/i su un totale di %3 layer")
                         .arg(m_tree->currentItem() != nullptr ? m_tree->currentItem()->text(0) : tr("Tutti"))
                         .arg(m_filter->rowCount()).arg(m_model->rowCount()));
}

void LC_AcadLayerPalette::message(const QString& text) const {
    if (RS_DIALOGFACTORY != nullptr) RS_DIALOGFACTORY->commandMessage(text);
}

QList<RS_Layer*> LC_AcadLayerPalette::targets(RS_Layer* clicked) const {
    QList<RS_Layer*> list;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows()) {
        if (RS_Layer* l = m_model->at(m_filter->mapToSource(i).row())) list << l;
    }
    if (clicked != nullptr && !list.contains(clicked)) return {clicked};
    return list;
}

void LC_AcadLayerPalette::changed() {
    if (m_graphic != nullptr) {
        m_graphic->setModified(true);
        m_graphic->updateInserts();
    }
    if (m_view != nullptr) m_view->redraw();
    scheduleReload();
}

void LC_AcadLayerPalette::makeCurrent(RS_Layer* layer) {
    if (layer == nullptr || m_graphic == nullptr) return;
    if (isCold(layer)) {
        message(tr("Impossibile rendere corrente un layer congelato."));
        return;
    }
    m_graphic->activateChosenLayer(layer);
    reload();
    emit editFinished();
}

void LC_AcadLayerPalette::rename(RS_Layer* layer, const QString& name) {
    if (layer == nullptr || m_graphic == nullptr || name.isEmpty() || name == layer->getName()) return;
    static const QRegularExpression forbidden(QStringLiteral("[<>/\\\\\":;?*|,=`]"));
    if (name.contains(forbidden)) {
        message(tr("Il nome del layer non puo' contenere < > / \\ \" : ; ? * | , = `"));
        return;
    }
    if (m_layers->find(name) != nullptr) {
        message(tr("Il layer \"%1\" esiste gia'.").arg(name));
        return;
    }
    RS_Layer copy(*layer);
    copy.setName(name);
    m_graphic->editLayer(layer, copy);
    changed();
}

void LC_AcadLayerPalette::newLayer() {
    if (m_graphic == nullptr) return;
    // Come AutoCAD: "Layer1", "Layer2"... con le proprieta' del layer selezionato, nome subito modificabile.
    int n = 1;
    while (m_layers->find(QStringLiteral("Layer%1").arg(n)) != nullptr) ++n;
    const QString name = QStringLiteral("Layer%1").arg(n);
    RS_Layer* model = m_model->at(m_filter->mapToSource(m_table->currentIndex()).row());
    if (model == nullptr) model = m_layers->getActive();
    RS_Layer* previous = m_layers->getActive();
    auto* layer = new RS_Layer(name);
    if (model != nullptr) layer->setPen(model->getPen());
    m_graphic->addLayer(layer);
    // In AutoCAD il nuovo layer non diventa corrente.
    if (previous != nullptr) m_graphic->activateLayer(previous, true);
    changed();
    // A elenco aggiornato: prima, l'aggiornamento toglierebbe la selezione del nome.
    QTimer::singleShot(40, this, [this, name]() {
        for (int r = 0; r < m_filter->rowCount(); ++r) {
            const QModelIndex i = m_filter->index(r, ColName);
            if (i.data().toString() != name) continue;
            m_table->setCurrentIndex(i);
            m_table->scrollTo(i);
            m_table->edit(i);
            break;
        }
    });
}

void LC_AcadLayerPalette::removeLayers() {
    if (m_graphic == nullptr) return;
    updateUsed();
    bool refused = false;
    for (RS_Layer* l : targets(nullptr)) {
        // Come AutoCAD: non si eliminano 0, Defpoints, il corrente e quelli in uso.
        if (l->getName() == "0" || l->getName().compare("defpoints", Qt::CaseInsensitive) == 0 ||
            l == m_layers->getActive() || m_model->used.contains(l)) {
            refused = true;
            continue;
        }
        m_graphic->removeLayer(l);
    }
    if (refused) {
        message(tr("Non e' possibile eliminare il layer 0, Defpoints, il layer corrente e i layer che contengono oggetti."));
    }
    changed();
}

void LC_AcadLayerPalette::onDoubleClicked(const QModelIndex& index) {
    if (index.column() == ColState || index.column() == ColName) makeCurrent(m_model->at(index.row()));
}

void LC_AcadLayerPalette::onClicked(const QModelIndex& index) {
    RS_Layer* clicked = m_model->at(index.row());
    if (clicked == nullptr || m_graphic == nullptr) return;
    const QList<RS_Layer*> list = targets(clicked);
    const auto setHidden = [this](RS_Layer* l, const bool off, const bool cold) {
        const bool hidden = off || cold;
        if (hidden) {
            l->setHiddenAs(off && cold ? RS_Layer::HiddenAs::FrozenAndOff
                                       : cold ? RS_Layer::HiddenAs::Frozen : RS_Layer::HiddenAs::Off);
        }
        if (l->isFrozen() != hidden) m_graphic->toggleFreezeLayers({l});
    };
    switch (index.column()) {
        case ColOn: {
            const bool off = !isOff(clicked);
            for (RS_Layer* l : list) {
                if (off && l == m_layers->getActive()) message(tr("Il layer corrente e' stato disattivato."));
                setHidden(l, off, isCold(l));
            }
            break;
        }
        case ColFreeze: {
            const bool cold = !isCold(clicked);
            for (RS_Layer* l : list) {
                if (cold && l == m_layers->getActive()) {
                    message(tr("Impossibile congelare il layer corrente."));
                    continue;
                }
                setHidden(l, isOff(l), cold);
            }
            break;
        }
        case ColVpFreeze: {
            const LC_ViewportEntity* v = viewport();
            const bool cold = v == nullptr || !lc_acad::frozenIn(*v, clicked->getName());
            QStringList names;
            for (const RS_Layer* l : list) names << l->getName();
            changeViewport([&names, cold](LC_ViewportEntity* w) { lc_acad::freezeIn(*w, names, cold); });
            return;
        }
        case ColLock: {
            const bool lock = !clicked->isLocked();
            QList<RS_Layer*> change;
            for (RS_Layer* l : list) if (l->isLocked() != lock) change << l;
            m_graphic->toggleLockLayers(change);
            break;
        }
        case ColPrint: {
            const bool print = !clicked->isPrint();
            QList<RS_Layer*> change;
            for (RS_Layer* l : list) if (l->isPrint() != print) change << l;
            m_graphic->togglePrintLayers(change);
            break;
        }
        case ColColor: {
            RS_Color color = clicked->getPen().getColor();
            if (!lc_acad::pickColor(this, color, false)) return;
            for (RS_Layer* l : list) {
                RS_Layer copy(*l);
                RS_Pen pen = copy.getPen();
                pen.setColor(color);
                copy.setPen(pen);
                m_graphic->editLayer(l, copy);
            }
            break;
        }
        case ColLineType: {
            RS_Pen chosen = clicked->getPen();
            if (!lc_acad::pickLineType(this, &m_graphic->getLineTypeList(), chosen)) return;
            for (RS_Layer* l : list) {
                RS_Layer copy(*l);
                RS_Pen pen = chosen;
                pen.setColor(copy.getPen().getColor());
                pen.setWidth(copy.getPen().getWidth());
                copy.setPen(pen);
                m_graphic->editLayer(l, copy);
            }
            break;
        }
        case ColWidth: {
            RS2::LineWidth width = clicked->getPen().getWidth();
            if (!lc_acad::pickLineWidth(this, width)) return;
            for (RS_Layer* l : list) {
                RS_Layer copy(*l);
                RS_Pen pen = copy.getPen();
                pen.setWidth(width);
                copy.setPen(pen);
                m_graphic->editLayer(l, copy);
            }
            break;
        }
        default:
            return;
    }
    changed();
}

void LC_AcadLayerPalette::showMenu(const QPoint& pos) {
    const QModelIndex i = m_table->indexAt(pos);
    RS_Layer* layer = i.isValid() ? m_model->at(m_filter->mapToSource(i).row()) : nullptr;
    QMenu menu(this);
    QAction* side = menu.addAction(tr("Mostra struttura filtri"));
    side->setCheckable(true);
    side->setChecked(!m_side->isHidden());
    connect(side, &QAction::toggled, this, [this](const bool on) { showSide(on); });
    menu.addSeparator();
    connect(menu.addAction(tr("Imposta corrente")), &QAction::triggered, this, [this, layer]() { makeCurrent(layer); });
    connect(menu.addAction(tr("Nuovo layer")), &QAction::triggered, this, [this]() { newLayer(); });
    if (i.isValid() && layer != nullptr && layer->getName() != "0") {
        connect(menu.addAction(tr("Rinomina layer\tF2")), &QAction::triggered, this,
                [this, i]() { m_table->edit(i.siblingAtColumn(ColName)); });
    }
    connect(menu.addAction(tr("Elimina layer")), &QAction::triggered, this, [this]() { removeLayers(); });
    menu.addSeparator();
    connect(menu.addAction(tr("Seleziona tutto")), &QAction::triggered, m_table, &QTableView::selectAll);
    connect(menu.addAction(tr("Deseleziona tutto")), &QAction::triggered, m_table, &QTableView::clearSelection);
    connect(menu.addAction(tr("Inverti selezione")), &QAction::triggered, this, [this]() {
        const QModelIndex first = m_filter->index(0, 0), last = m_filter->index(m_filter->rowCount() - 1, ColCount - 1);
        m_table->selectionModel()->select(QItemSelection(first, last), QItemSelectionModel::Toggle);
    });
    menu.exec(m_table->viewport()->mapToGlobal(pos));
}
