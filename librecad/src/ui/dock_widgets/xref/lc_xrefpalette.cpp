// ALCOCAD - tavolozza "Riferimenti esterni" (comando XRIF), come in AutoCAD.
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include "lc_action_block_insert.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_math.h"
#include "rs_pen.h"
#include "rs_units.h"
#include "lc_xrefpalette.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "lc_viewportlayers.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_entitycontainer.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_layerlist.h"

namespace {
QString statusText(int s) {
    switch (s) {
    case 1: return QObject::tr("Caricato");
    case 2: return QObject::tr("Non trovato");
    case 3: return QObject::tr("Non caricato");
    case 4: return QObject::tr("Da ricaricare");
    default: return QObject::tr("Non risolto");
    }
}
QString sizeText(qint64 bytes) {
    if (bytes < 1024) return QString::number(bytes) + QStringLiteral(" B");
    return QString::number((bytes + 1023) / 1024) + QStringLiteral(" KB");
}
// Tutte le entita' INSERT che usano il blocco, anche dentro altri blocchi.
void collectInserts(RS_EntityContainer* c, const QString& name, QList<RS_Entity*>& out) {
    for (RS_Entity* e : *c) {
        if (e == nullptr) continue;
        if (e->rtti() == RS2::EntityInsert &&
            static_cast<RS_Insert*>(e)->getName().compare(name, Qt::CaseInsensitive) == 0)
            out << e;
    }
}
} // namespace

LC_XrefPalette::LC_XrefPalette(QWidget* parent) : QWidget(parent) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(2, 2, 2, 2);
    lay->setSpacing(2);
    auto* bar = new QToolBar(this);
    bar->setIconSize(QSize(20, 20));
    QAction* attach = bar->addAction(QIcon(QStringLiteral(":/icons/insert_active_block.lci")), tr("Allega DWG..."));
    attach->setToolTip(tr("Allega DWG (ALLEGA)"));
    connect(attach, &QAction::triggered, this, &LC_XrefPalette::attachDwg);
    QAction* reloadAll = bar->addAction(QIcon(QStringLiteral(":/icons/redraw.lci")), tr("Ricarica tutti i riferimenti"));
    connect(reloadAll, &QAction::triggered, this, [this]() {
        RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
        if (g == nullptr) return;
        for (unsigned i = 0; i < g->countBlocks(); ++i) {
            RS_Block* b = g->blockAt(i);
            if (b != nullptr && b->isXref() && b->xrefStatus() != 3) reload(b);
        }
        refresh();
    });
    lay->addWidget(bar);

    m_tree = new QTreeWidget(this);
    m_tree->setRootIsDecorated(false);
    m_tree->setHeaderLabels({tr("Nome riferimento"), tr("Stato"), tr("Dimensione"), tr("Tipo"),
                             tr("Data"), tr("Percorso salvato"), tr("Nella finestra")});
    // La colonna della finestra sta accanto al nome.
    m_tree->header()->moveSection(6, 1);
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, const int column) {
        if (column == 6) showInViewport(it->data(0, Qt::UserRole).toString(), it->checkState(6) == Qt::Checked);
    });
    m_tree->header()->setSectionResizeMode(QHeaderView::Interactive);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &LC_XrefPalette::showContextMenu);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this]() {
        RS_Block* b = selectedXref();
        if (b == nullptr) { m_details->clear(); return; }
        m_details->setText(tr("<b>%1</b><br>Stato: %2<br>Tipo: %3<br>Percorso salvato: %4<br>Trovato in: %5")
                               .arg(b->getName().toHtmlEscaped(), statusText(b->xrefStatus()),
                                    b->isXrefOverlay() ? tr("Sovrapponi") : tr("Allega"),
                                    b->xrefPath().toHtmlEscaped(),
                                    b->xrefResolvedPath().isEmpty() ? tr("-") : b->xrefResolvedPath().toHtmlEscaped()));
    });
    m_tree->setMinimumHeight(160);
    lay->addWidget(m_tree, 1);

    auto* detTitle = new QLabel(tr("Dettagli"), this);
    detTitle->setStyleSheet(QStringLiteral("font-weight: bold;"));
    lay->addWidget(detTitle);
    m_details = new QLabel(this);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details->setMinimumHeight(70);
    m_details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    lay->addWidget(m_details);

    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &LC_XrefPalette::fileChanged);
}

RS_Block* LC_XrefPalette::selectedXref() const {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    QTreeWidgetItem* it = m_tree->currentItem();
    if (g == nullptr || it == nullptr || it->parent() != nullptr || m_tree->indexOfTopLevelItem(it) == 0)
        return nullptr;
    return g->findBlock(it->data(0, Qt::UserRole).toString());
}

void LC_XrefPalette::refresh() {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    {
        // Ricostruisce l'elenco solo se qualcosa e' cambiato.
        QString sig = g != nullptr ? g->getFilename() : QStringLiteral("-");
        if (g != nullptr) {
            for (unsigned i = 0; i < g->countBlocks(); ++i) {
                RS_Block* b = g->blockAt(i);
                if (b != nullptr && b->isXref())
                    sig += QLatin1Char('|') + b->getName() + QString::number(b->xrefStatus()) +
                           b->xrefPath() + (b->isXrefOverlay() ? QStringLiteral("o") : QString());
            }
        }
        const LC_ViewportEntity* v = viewport ? viewport() : nullptr;
        sig += v != nullptr ? QStringLiteral("@%1;%2").arg(v->getId()).arg(v->frozenLayers().join(',')) : QStringLiteral("@");
        if (g != nullptr) sig += QString::number(g->displayedLayoutHandle());
        for (const QString& c : m_changed) sig += QStringLiteral("#") + c;
        if (sig == m_lastSig && m_tree->topLevelItemCount() > 0) return;
        m_lastSig = sig;
    }
    const QString keep = m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
    const QSignalBlocker quiet(m_tree);
    const LC_ViewportEntity* shownIn = viewport ? viewport() : nullptr;
    m_tree->setColumnHidden(6, g == nullptr || g->displayedLayoutHandle() == 0);
    m_tree->clear();
    if (g == nullptr) {
        updateWatcher();
        return;
    }
    // Prima riga: il disegno corrente, come in AutoCAD.
    auto* host = new QTreeWidgetItem(m_tree);
    const QFileInfo hostInfo(g->getFilename());
    host->setText(0, hostInfo.fileName().isEmpty() ? tr("Disegno corrente") : hostInfo.fileName());
    host->setText(1, tr("Aperto"));
    if (hostInfo.exists()) {
        host->setText(2, sizeText(hostInfo.size()));
        host->setText(4, hostInfo.lastModified().toString(QStringLiteral("dd/MM/yyyy HH:mm")));
    }
    host->setText(3, tr("Corrente"));
    QFont f = host->font(0);
    f.setBold(true);
    host->setFont(0, f);
    for (unsigned i = 0; i < g->countBlocks(); ++i) {
        RS_Block* b = g->blockAt(i);
        if (b == nullptr || !b->isXref() || b->isDeleted())
            continue;
        if (b->xrefStatus() == 1 && m_changed.contains(b->xrefResolvedPath()))
            b->setXrefStatus(4);
        auto* it = new QTreeWidgetItem(m_tree);
        it->setData(0, Qt::UserRole, b->getName());
        it->setText(0, b->getName());
        it->setText(1, statusText(b->xrefStatus()));
        const QFileInfo fi(b->xrefResolvedPath());
        if (!b->xrefResolvedPath().isEmpty() && fi.exists()) {
            it->setText(2, sizeText(fi.size()));
            it->setText(4, fi.lastModified().toString(QStringLiteral("dd/MM/yyyy HH:mm")));
        }
        it->setText(3, b->isXrefOverlay() ? tr("Sovrapponi") : tr("Allega"));
        it->setText(5, QDir::toNativeSeparators(b->xrefPath()));
        if (b->xrefStatus() == 2 || b->xrefStatus() == 4) {
            it->setForeground(1, QBrush(QColor(0xd9, 0x53, 0x4f)));
            QFont bf = it->font(1);
            bf.setBold(true);
            it->setFont(1, bf);
        }
        if (shownIn != nullptr) {
            // Spunta: l'XRIF si vede nella finestra attiva o selezionata.
            const int state = lc_acad::xrefShown(*g, *shownIn, b->getName());
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(6, state == 2 ? Qt::Checked : state == 1 ? Qt::PartiallyChecked : Qt::Unchecked);
            it->setText(6, state == 2 ? tr("Visibile") : state == 1 ? tr("In parte") : tr("Nascosto"));
        } else {
            it->setText(6, tr("(seleziona una finestra)"));
        }
        if (b->getName() == keep) m_tree->setCurrentItem(it);
    }
    for (const int c : {0, 1, 2, 3, 6}) m_tree->resizeColumnToContents(c);
    updateWatcher();
}

void LC_XrefPalette::showInViewport(const QString& name, const bool on) {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr || !changeViewports || name.isEmpty()) return;
    const QStringList layers = lc_acad::xrefLayers(*g, name);
    changeViewports([&layers, on](LC_ViewportEntity* v) { lc_acad::freezeIn(*v, layers, !on); });
    if (message) {
        message(on ? tr("XRIF \"%1\" visibile nella finestra.").arg(name) : tr("XRIF \"%1\" nascosto nella finestra (i suoi layer sono congelati).").arg(name));
    }
    QTimer::singleShot(0, this, [this]() { refresh(); });
}

void LC_XrefPalette::addViewportActions(QMenu& menu, const QString& name) {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    const LC_ViewportEntity* v = viewport ? viewport() : nullptr;
    if (g == nullptr || v == nullptr) return;
    const int state = lc_acad::xrefShown(*g, *v, name);
    QAction* shown = menu.addAction(tr("Visibile nella finestra"));
    shown->setCheckable(true);
    shown->setChecked(state != 0);
    connect(shown, &QAction::triggered, this, [this, name](const bool on) { showInViewport(name, on); });
    connect(menu.addAction(tr("Mostra solo questo nella finestra")), &QAction::triggered, this, [this, g, name]() {
        changeViewports([g, &name](LC_ViewportEntity* w) {
            for (const QString& other : lc_acad::xrefNames(*g)) lc_acad::freezeIn(*w, lc_acad::xrefLayers(*g, other), other != name);
        });
        refresh();
    });
    connect(menu.addAction(tr("Mostra tutti gli XRIF nella finestra")), &QAction::triggered, this, [this, g]() {
        changeViewports([g](LC_ViewportEntity* w) {
            for (const QString& other : lc_acad::xrefNames(*g)) lc_acad::freezeIn(*w, lc_acad::xrefLayers(*g, other), false);
        });
        refresh();
    });
    menu.addSeparator();
}

void LC_XrefPalette::updateWatcher() {
    QStringList want;
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g != nullptr) {
        for (unsigned i = 0; i < g->countBlocks(); ++i) {
            RS_Block* b = g->blockAt(i);
            if (b != nullptr && b->isXref() && !b->xrefResolvedPath().isEmpty())
                want << b->xrefResolvedPath();
        }
    }
    const QStringList have = m_watcher.files();
    for (const QString& p : have)
        if (!want.contains(p)) m_watcher.removePath(p);
    for (const QString& p : want)
        if (!have.contains(p) && QFileInfo::exists(p)) m_watcher.addPath(p);
}

void LC_XrefPalette::fileChanged(const QString& path) {
    m_changed.insert(path);
    // Alcuni programmi salvano scrivendo un file nuovo: si torna a osservarlo.
    if (!m_watcher.files().contains(path) && QFileInfo::exists(path))
        m_watcher.addPath(path);
    if (message)
        message(tr("Un riferimento esterno e' stato modificato e potrebbe essere necessario ricaricarlo: %1 "
                   "(XRIF > tasto destro > Ricarica).").arg(QDir::toNativeSeparators(path)));
    refresh();
}

void LC_XrefPalette::reload(RS_Block* block) {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr || block == nullptr) return;
    const bool ok = RS_FilterDXFRW::reloadXref(g, block, g->getFilename());
    m_changed.remove(block->xrefResolvedPath());
    if (message)
        message(ok ? tr("Riferimento \"%1\" ricaricato.").arg(block->getName())
                   : tr("Riferimento \"%1\" non trovato: %2").arg(block->getName(), block->xrefPath()));
    g->setModified(true);
    if (redraw) redraw();
}

void LC_XrefPalette::unload(RS_Block* block) {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr || block == nullptr) return;
    block->clear();
    block->setXrefStatus(3);
    g->updateInserts();
    g->setModified(true);
    if (redraw) redraw();
}

void LC_XrefPalette::detach(RS_Block* block) {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr || block == nullptr) return;
    const QString name = block->getName();
    QList<RS_Entity*> inserts;
    collectInserts(g, name, inserts);
    for (unsigned i = 0; i < g->countBlocks(); ++i) {
        RS_Block* b = g->blockAt(i);
        if (b != nullptr && b != block) collectInserts(b, name, inserts);
    }
    for (RS_Entity* e : inserts) {
        if (RS_EntityContainer* p = e->getParent()) p->removeEntity(e);
    }
    // Blocchi e layer che venivano dal file esterno.
    RS_BlockList* bl = g->getBlockList();
    const QString prefix = name + QLatin1Char('|');
    for (int i = bl->count() - 1; i >= 0; --i) {
        RS_Block* b = bl->at(i);
        if (b != nullptr && b->isXrefDependent() && b->getName().startsWith(prefix)) bl->remove(b);
    }
    bl->remove(block);
    RS_LayerList* ll = g->getLayerList();
    for (int i = static_cast<int>(ll->count()) - 1; i >= 0; --i) {
        RS_Layer* l = ll->at(i);
        if (l != nullptr && l->getName().startsWith(prefix) && l != ll->getActive()) g->removeLayer(l);
    }
    g->setModified(true);
    if (message) message(tr("Riferimento \"%1\" staccato.").arg(name));
    if (redraw) redraw();
}

void LC_XrefPalette::bind(RS_Block* block) {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr || block == nullptr) return;
    if (block->xrefStatus() != 1 && block->xrefStatus() != 4) {
        QMessageBox::warning(this, tr("Unisci"), tr("Il riferimento deve essere caricato per poterlo unire."));
        return;
    }
    const QString name = block->getName();
    const QString prefix = name + QLatin1Char('|');
    const QString bound = name + QStringLiteral("$0$");
    // Layer "X|L" -> "X$0$L" (convenzione Unisci di AutoCAD).
    RS_LayerList* ll = g->getLayerList();
    QHash<RS_Layer*, QString> layerNames;
    for (unsigned i = 0; i < ll->count(); ++i) {
        RS_Layer* l = ll->at(i);
        if (l != nullptr && l->getName().startsWith(prefix))
            layerNames.insert(l, bound + l->getName().mid(prefix.size()));
    }
    if (!layerNames.isEmpty()) ll->renameLayers(layerNames);
    // Blocchi annidati "X|B" -> "X$0$B", e le loro chiamate.
    RS_BlockList* bl = g->getBlockList();
    QHash<QString, QString> renamed;
    for (int i = 0; i < bl->count(); ++i) {
        RS_Block* b = bl->at(i);
        if (b != nullptr && b->isXrefDependent() && b->getName().startsWith(prefix)) {
            const QString nn = bound + b->getName().mid(prefix.size());
            renamed.insert(b->getName(), nn);
            b->setName(nn);
            b->setXrefDependent(false);
        }
    }
    const auto fixInserts = [&renamed](RS_EntityContainer* c) {
        for (RS_Entity* e : *c) {
            if (e != nullptr && e->rtti() == RS2::EntityInsert) {
                auto* ins = static_cast<RS_Insert*>(e);
                const auto it = renamed.constFind(ins->getName());
                if (it != renamed.constEnd()) ins->setName(*it);
            }
        }
    };
    fixInserts(block);
    for (int i = 0; i < bl->count(); ++i)
        if (RS_Block* b = bl->at(i)) fixInserts(b);
    block->setXref(QString(), false);
    block->setXrefStatus(0);
    block->setXrefResolvedPath(QString());
    g->updateInserts();
    g->setModified(true);
    if (message) message(tr("Riferimento \"%1\" unito al disegno come blocco.").arg(name));
    if (redraw) redraw();
}

void LC_XrefPalette::changePath(RS_Block* block) {
    if (block == nullptr) return;
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Seleziona nuovo percorso"), QFileInfo(block->xrefResolvedPath()).absolutePath(),
        tr("Disegni (*.dwg *.dxf)"));
    if (file.isEmpty()) return;
    block->setXref(file, block->isXrefOverlay());
    reload(block);
}

void LC_XrefPalette::showContextMenu(const QPoint& pos) {
    QTreeWidgetItem* it = m_tree->itemAt(pos);
    if (it != nullptr) m_tree->setCurrentItem(it);
    RS_Block* b = selectedXref();
    QMenu menu(this);
    if (b != nullptr) {
        addViewportActions(menu, b->getName());
        menu.addAction(tr("Apri"), this, [this, b]() {
            if (openFile && !b->xrefResolvedPath().isEmpty()) openFile(b->xrefResolvedPath());
        });
        menu.addSeparator();
        menu.addAction(tr("Allega..."), this, &LC_XrefPalette::attachDwg);
        menu.addAction(tr("Scarica"), this, [this, b]() { unload(b); refresh(); });
        menu.addAction(tr("Ricarica"), this, [this, b]() { reload(b); refresh(); });
        menu.addAction(tr("Stacca"), this, [this, b]() {
            if (QMessageBox::question(this, tr("Stacca"),
                                      tr("Staccare \"%1\"? Tutte le sue occorrenze verranno tolte dal disegno.")
                                          .arg(b->getName())) == QMessageBox::Yes) {
                detach(b);
                refresh();
            }
        });
        menu.addAction(tr("Unisci..."), this, [this, b]() { bind(b); refresh(); });
        menu.addSeparator();
        QMenu* type = menu.addMenu(tr("Tipo di riferimento"));
        QAction* a1 = type->addAction(tr("Allega"), this, [b, this]() { b->setXref(b->xrefPath(), false); refresh(); });
        QAction* a2 = type->addAction(tr("Sovrapponi"), this, [b, this]() { b->setXref(b->xrefPath(), true); refresh(); });
        a1->setCheckable(true); a2->setCheckable(true);
        a1->setChecked(!b->isXrefOverlay()); a2->setChecked(b->isXrefOverlay());
        QMenu* path = menu.addMenu(tr("Percorso"));
        path->addAction(tr("Rendi assoluto"), this, [b, this]() {
            if (!b->xrefResolvedPath().isEmpty()) b->setXref(b->xrefResolvedPath(), b->isXrefOverlay());
            refresh();
        });
        path->addAction(tr("Rendi relativo"), this, [b, this]() {
            RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
            if (g == nullptr || g->getFilename().isEmpty() || b->xrefResolvedPath().isEmpty()) {
                QMessageBox::information(this, tr("Percorso"), tr("Salva prima il disegno corrente."));
                return;
            }
            b->setXref(QDir(QFileInfo(g->getFilename()).absolutePath()).relativeFilePath(b->xrefResolvedPath()),
                       b->isXrefOverlay());
            refresh();
        });
        path->addAction(tr("Rimuovi percorso"), this, [b, this]() {
            b->setXref(QFileInfo(b->xrefPath()).fileName(), b->isXrefOverlay());
            refresh();
        });
        path->addAction(tr("Seleziona nuovo percorso..."), this, [b, this]() { changePath(b); refresh(); });
    } else {
        menu.addAction(tr("Allega DWG..."), this, &LC_XrefPalette::attachDwg);
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

namespace {

/// Anteprima vettoriale semplice del contenuto di un blocco.
class AlcoXrefPreview : public QWidget {
public:
    explicit AlcoXrefPreview(QWidget* parent) : QWidget(parent) { setMinimumSize(260, 150); }
    void setBlock(RS_Block* b) {
        m_block = b;
        if (b != nullptr) {
            // I blocchi annidati vanno aggiornati prima di disegnarli.
            std::function<void(RS_EntityContainer*, int)> upd = [&](RS_EntityContainer* c, int depth) {
                if (depth > 8) return;
                for (RS_Entity* e : *c) {
                    if (e != nullptr && e->rtti() == RS2::EntityInsert) {
                        auto* ins = static_cast<RS_Insert*>(e);
                        if (ins->count() == 0) ins->update();
                        upd(ins, depth + 1);
                    }
                }
            };
            upd(b, 0);
            b->calculateBorders();
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(33, 40, 48));
        if (m_block == nullptr) return;
        RS_Vector mn = m_block->getMin(), mx = m_block->getMax();
        if (!mn.valid || !mx.valid || mx.x - mn.x <= 0.0 && mx.y - mn.y <= 0.0) return;
        const double w = std::max(mx.x - mn.x, 1e-9), h = std::max(mx.y - mn.y, 1e-9);
        const double sc = std::min((width() - 16) / w, (height() - 16) / h);
        const double ox = (width() - w * sc) / 2.0, oy = (height() - h * sc) / 2.0;
        auto map = [&](const RS_Vector& v) {
            return QPointF(ox + (v.x - mn.x) * sc, height() - (oy + (v.y - mn.y) * sc));
        };
        p.setRenderHint(QPainter::Antialiasing, true);
        int budget = 60000;
        std::function<void(RS_EntityContainer*, int)> draw = [&](RS_EntityContainer* c, int depth) {
            if (depth > 8) return;
            for (RS_Entity* e : *c) {
                if (--budget < 0) return;
                if (e == nullptr || !e->isVisible()) continue;
                RS_Color col = e->getPen(true).getColor();
                QColor qc = col.isByLayer() || col.isByBlock() ? QColor(220, 220, 220) : col.toQColor();
                if (qc.lightness() < 60) qc = QColor(220, 220, 220);
                p.setPen(QPen(qc, 0));
                switch (e->rtti()) {
                case RS2::EntityLine:
                    p.drawLine(map(e->getStartpoint()), map(e->getEndpoint()));
                    break;
                case RS2::EntityCircle: {
                    const auto* ci = static_cast<RS_Circle*>(e);
                    const double r = ci->getRadius() * sc;
                    p.drawEllipse(map(ci->getCenter()), r, r);
                    break;
                }
                case RS2::EntityArc: {
                    const auto* a = static_cast<RS_Arc*>(e);
                    const double r = a->getRadius() * sc;
                    const QPointF c0 = map(a->getCenter());
                    double a1 = RS_Math::rad2deg(a->getAngle1()), a2 = RS_Math::rad2deg(a->getAngle2());
                    double span = a->isReversed() ? -(a1 - a2) : a2 - a1;
                    if (!a->isReversed() && span < 0) span += 360.0;
                    if (a->isReversed() && span > 0) span -= 360.0;
                    p.drawArc(QRectF(c0.x() - r, c0.y() - r, 2 * r, 2 * r),
                              int(a1 * 16), int(span * 16));
                    break;
                }
                default:
                    if (e->isContainer()) {
                        draw(static_cast<RS_EntityContainer*>(e), depth + 1);
                    } else if (e->isAtomic()) {
                        p.drawLine(map(e->getStartpoint()), map(e->getEndpoint()));
                    }
                    break;
                }
            }
        };
        draw(m_block, 0);
    }
private:
    RS_Block* m_block = nullptr;
};

QDoubleSpinBox* alcoSpin(QWidget* parent, double v, double mn, double mx, int dec) {
    auto* sp = new QDoubleSpinBox(parent);
    sp->setRange(mn, mx);
    sp->setDecimals(dec);
    sp->setValue(v);
    sp->setLocale(QLocale::c());
    sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
    return sp;
}

} // namespace

RS_Block* LC_XrefPalette::loadXrefFile(RS_Graphic* g, const QString& file, bool overlay, bool& created) {
    created = false;
    QString name = QFileInfo(file).completeBaseName();
    RS_Block* existing = g->findBlock(name);
    if (existing != nullptr && !existing->isXref()) {
        int n = 1;
        while (g->findBlock(name + QStringLiteral("_") + QString::number(n)) != nullptr) ++n;
        name += QStringLiteral("_") + QString::number(n);
        existing = nullptr;
    }
    RS_Block* block = existing;
    if (block == nullptr) {
        block = new RS_Block(g, RS_BlockData(name, RS_Vector(0.0, 0.0), false));
        if (!g->addBlock(block)) return nullptr;
        created = true;
    }
    // Percorso relativo se il disegno corrente e' gia' salvato, come AutoCAD.
    QString stored = file;
    if (!g->getFilename().isEmpty())
        stored = QDir(QFileInfo(g->getFilename()).absolutePath()).relativeFilePath(file);
    block->setXref(stored, overlay);
    if (!RS_FilterDXFRW::reloadXref(g, block, g->getFilename())) {
        block->setXref(file, overlay);
        RS_FilterDXFRW::reloadXref(g, block, g->getFilename());
    }
    if (block->xrefStatus() != 1) {
        if (created) { g->removeBlock(block); }
        created = false;
        return nullptr;
    }
    return block;
}

void LC_XrefPalette::attachDwg() {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr) return;
    const QString hostDir = g->getFilename().isEmpty() ? QString() : QFileInfo(g->getFilename()).absolutePath();
    auto pickFile = [this, g, hostDir](QWidget* parent) -> QString {
        const QString file = QFileDialog::getOpenFileName(
            parent, tr("Seleziona file di riferimento"), hostDir, tr("Disegni (*.dwg *.dxf)"));
        if (file.isEmpty()) return QString();
        if (QFileInfo(file).absoluteFilePath() == QFileInfo(g->getFilename()).absoluteFilePath()) {
            QMessageBox::warning(parent, tr("Allega"), tr("Un disegno non puo' fare riferimento a se stesso."));
            return QString();
        }
        return file;
    };

    QString file;
    RS_Block* preselected = selectedXref();
    if (preselected == nullptr) {
        file = pickFile(this);
        if (file.isEmpty()) return;
    }

    // ---- Finestra "Attacca riferimento esterno" come AutoCAD ----
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Attacca riferimento esterno"));
    auto* main = new QVBoxLayout(&dlg);

    auto* top = new QHBoxLayout();
    top->addWidget(new QLabel(tr("Nome:"), &dlg));
    auto* nameCombo = new QComboBox(&dlg);
    nameCombo->setMinimumWidth(320);
    top->addWidget(nameCombo, 1);
    auto* browse = new QPushButton(tr("Sfoglia..."), &dlg);
    top->addWidget(browse);
    top->addStretch(1);
    main->addLayout(top);
    auto* pathLabel = new QLabel(&dlg);
    pathLabel->setStyleSheet(QStringLiteral("color: gray;"));
    main->addWidget(pathLabel);

    auto* cols = new QHBoxLayout();
    main->addLayout(cols);

    // Colonna 1: anteprima e tipo
    auto* c1 = new QVBoxLayout();
    auto* gbPrev = new QGroupBox(tr("Anteprima"), &dlg);
    auto* lp = new QVBoxLayout(gbPrev);
    auto* preview = new AlcoXrefPreview(gbPrev);
    lp->addWidget(preview);
    c1->addWidget(gbPrev, 1);
    auto* gbType = new QGroupBox(tr("Tipo di riferimento"), &dlg);
    auto* lt = new QHBoxLayout(gbType);
    auto* rbAttach = new QRadioButton(tr("Attaccato"), gbType);
    auto* rbOverlay = new QRadioButton(tr("Sovrapposto"), gbType);
    rbAttach->setChecked(true);
    lt->addWidget(rbAttach);
    lt->addWidget(rbOverlay);
    c1->addWidget(gbType);
    cols->addLayout(c1, 3);

    // Colonna 2: scala e punto di inserimento
    auto* c2 = new QVBoxLayout();
    auto* gbScale = new QGroupBox(tr("Scala"), &dlg);
    auto* ls = new QGridLayout(gbScale);
    auto* scaleOnScreen = new QCheckBox(tr("Specifica sullo schermo"), gbScale);
    ls->addWidget(scaleOnScreen, 0, 0, 1, 2);
    auto* sx = alcoSpin(gbScale, 1.0, -1e9, 1e9, 4);
    auto* sy = alcoSpin(gbScale, 1.0, -1e9, 1e9, 4);
    auto* sz = alcoSpin(gbScale, 1.0, -1e9, 1e9, 4);
    ls->addWidget(new QLabel(QStringLiteral("X:"), gbScale), 1, 0); ls->addWidget(sx, 1, 1);
    ls->addWidget(new QLabel(QStringLiteral("Y:"), gbScale), 2, 0); ls->addWidget(sy, 2, 1);
    ls->addWidget(new QLabel(QStringLiteral("Z:"), gbScale), 3, 0); ls->addWidget(sz, 3, 1);
    auto* uniform = new QCheckBox(tr("Scala uniforme"), gbScale);
    ls->addWidget(uniform, 4, 1);
    c2->addWidget(gbScale);
    auto* gbPt = new QGroupBox(tr("Punto di inserimento"), &dlg);
    auto* lpt = new QGridLayout(gbPt);
    auto* ptOnScreen = new QCheckBox(tr("Specifica sullo schermo"), gbPt);
    ptOnScreen->setChecked(true);
    lpt->addWidget(ptOnScreen, 0, 0, 1, 2);
    auto* px = alcoSpin(gbPt, 0.0, -1e12, 1e12, 4);
    auto* py = alcoSpin(gbPt, 0.0, -1e12, 1e12, 4);
    auto* pz = alcoSpin(gbPt, 0.0, -1e12, 1e12, 4);
    lpt->addWidget(new QLabel(QStringLiteral("X:"), gbPt), 1, 0); lpt->addWidget(px, 1, 1);
    lpt->addWidget(new QLabel(QStringLiteral("Y:"), gbPt), 2, 0); lpt->addWidget(py, 2, 1);
    lpt->addWidget(new QLabel(QStringLiteral("Z:"), gbPt), 3, 0); lpt->addWidget(pz, 3, 1);
    c2->addWidget(gbPt);
    cols->addLayout(c2, 2);

    // Colonna 3: percorso, rotazione, unita'
    auto* c3 = new QVBoxLayout();
    auto* gbPath = new QGroupBox(tr("Tipo di percorso"), &dlg);
    auto* lpa = new QVBoxLayout(gbPath);
    auto* pathType = new QComboBox(gbPath);
    pathType->addItems({tr("Percorso completo"), tr("Percorso relativo"), tr("Nessun percorso")});
    pathType->setCurrentIndex(g->getFilename().isEmpty() ? 0 : 1);
    lpa->addWidget(pathType);
    c3->addWidget(gbPath);
    auto* gbRot = new QGroupBox(tr("Rotazione"), &dlg);
    auto* lr = new QGridLayout(gbRot);
    auto* rotOnScreen = new QCheckBox(tr("Specifica sullo schermo"), gbRot);
    lr->addWidget(rotOnScreen, 0, 0, 1, 2);
    auto* ang = alcoSpin(gbRot, 0.0, -360.0, 360.0, 4);
    lr->addWidget(new QLabel(tr("Angolo:"), gbRot), 1, 0); lr->addWidget(ang, 1, 1);
    c3->addWidget(gbRot);
    auto* gbUnit = new QGroupBox(tr("Unità blocco"), &dlg);
    auto* lu = new QGridLayout(gbUnit);
    auto* unitVal = new QLabel(gbUnit);
    auto* factVal = new QLabel(gbUnit);
    unitVal->setFrameShape(QFrame::StyledPanel);
    factVal->setFrameShape(QFrame::StyledPanel);
    lu->addWidget(new QLabel(tr("Unità:"), gbUnit), 0, 0); lu->addWidget(unitVal, 0, 1);
    lu->addWidget(new QLabel(tr("Fattore:"), gbUnit), 1, 0); lu->addWidget(factVal, 1, 1);
    c3->addWidget(gbUnit);
    c3->addStretch(1);
    cols->addLayout(c3, 2);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    main->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // Valori ricordati come in AutoCAD.
    {
        QSettings st;
        st.beginGroup(QStringLiteral("ALCOCAD/XrefAttach"));
        scaleOnScreen->setChecked(st.value(QStringLiteral("scaleOnScreen"), false).toBool());
        rotOnScreen->setChecked(st.value(QStringLiteral("rotOnScreen"), false).toBool());
        ptOnScreen->setChecked(st.value(QStringLiteral("ptOnScreen"), true).toBool());
        uniform->setChecked(st.value(QStringLiteral("uniform"), false).toBool());
        if (st.contains(QStringLiteral("pathType")) && !g->getFilename().isEmpty())
            pathType->setCurrentIndex(st.value(QStringLiteral("pathType")).toInt());
        st.endGroup();
    }

    auto syncEnabled = [&]() {
        const bool sOn = scaleOnScreen->isChecked();
        sx->setEnabled(!sOn);
        sy->setEnabled(!sOn && !uniform->isChecked());
        sz->setEnabled(!sOn && !uniform->isChecked());
        uniform->setEnabled(!sOn);
        px->setEnabled(!ptOnScreen->isChecked());
        py->setEnabled(!ptOnScreen->isChecked());
        pz->setEnabled(!ptOnScreen->isChecked());
        ang->setEnabled(!rotOnScreen->isChecked());
        if (uniform->isChecked()) { sy->setValue(sx->value()); sz->setValue(sx->value()); }
    };
    connect(scaleOnScreen, &QCheckBox::toggled, &dlg, syncEnabled);
    connect(ptOnScreen, &QCheckBox::toggled, &dlg, syncEnabled);
    connect(rotOnScreen, &QCheckBox::toggled, &dlg, syncEnabled);
    connect(uniform, &QCheckBox::toggled, &dlg, syncEnabled);
    connect(sx, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (uniform->isChecked()) { sy->setValue(v); sz->setValue(v); }
    });

    // Blocchi creati provvisoriamente (tolti se si annulla).
    QList<RS_Block*> temp;
    RS_Block* current = nullptr;
    auto showBlock = [&](RS_Block* b) {
        current = b;
        preview->setBlock(b);
        if (b == nullptr) { pathLabel->clear(); unitVal->clear(); factVal->clear(); return; }
        pathLabel->setText(tr("Trovato in: %1").arg(b->xrefResolvedPath()));
        rbOverlay->setChecked(b->isXrefOverlay());
        rbAttach->setChecked(!b->isXrefOverlay());
        const RS2::Unit bu = RS_Units::dxfint2unit(b->getInsertionUnits());
        const RS2::Unit hu = g->getUnit();
        unitVal->setText(RS_Units::unitToString(bu == RS2::None ? hu : bu));
        double f = 1.0;
        if (bu != RS2::None && hu != RS2::None && bu != hu) f = RS_Units::convert(1.0, bu, hu);
        factVal->setText(QString::number(f, 'g', 8));
    };
    auto fillNames = [&]() {
        const QSignalBlocker blk(nameCombo);
        nameCombo->clear();
        for (unsigned i = 0; i < g->countBlocks(); ++i) {
            RS_Block* b = g->blockAt(i);
            if (b != nullptr && b->isXref() && !b->isXrefDependent()) nameCombo->addItem(b->getName());
        }
        if (current != nullptr) nameCombo->setCurrentText(current->getName());
    };
    auto loadFile = [&](const QString& f) -> bool {
        bool created = false;
        RS_Block* b = loadXrefFile(g, f, false, created);
        if (b == nullptr) {
            QMessageBox::warning(&dlg, tr("Allega"), tr("Impossibile leggere il file:\n%1").arg(f));
            return false;
        }
        if (created) temp.append(b);
        showBlock(b);
        fillNames();
        return true;
    };

    if (preselected != nullptr) {
        showBlock(preselected);
        fillNames();
    } else if (!loadFile(file)) {
        return;
    }
    connect(nameCombo, &QComboBox::currentTextChanged, &dlg, [&](const QString& n) {
        if (RS_Block* b = g->findBlock(n)) showBlock(b);
    });
    connect(browse, &QPushButton::clicked, &dlg, [&]() {
        const QString f = pickFile(&dlg);
        if (!f.isEmpty()) loadFile(f);
    });
    syncEnabled();
    dlg.resize(860, 480);

    const bool ok = dlg.exec() == QDialog::Accepted && current != nullptr;
    // Toglie i blocchi provvisori non scelti.
    for (RS_Block* b : temp) {
        if (!ok || b != current) {
            g->removeBlock(b);
        }
    }
    if (!ok) { refresh(); return; }

    {
        QSettings st;
        st.beginGroup(QStringLiteral("ALCOCAD/XrefAttach"));
        st.setValue(QStringLiteral("scaleOnScreen"), scaleOnScreen->isChecked());
        st.setValue(QStringLiteral("rotOnScreen"), rotOnScreen->isChecked());
        st.setValue(QStringLiteral("ptOnScreen"), ptOnScreen->isChecked());
        st.setValue(QStringLiteral("uniform"), uniform->isChecked());
        st.setValue(QStringLiteral("pathType"), pathType->currentIndex());
        st.endGroup();
    }

    RS_Block* block = current;
    // Tipo e percorso scelti.
    const QString resolved = block->xrefResolvedPath().isEmpty() ? block->xrefPath() : block->xrefResolvedPath();
    QString stored = resolved;
    if (pathType->currentIndex() == 1 && !g->getFilename().isEmpty())
        stored = QDir(QFileInfo(g->getFilename()).absolutePath()).relativeFilePath(resolved);
    else if (pathType->currentIndex() == 2)
        stored = QFileInfo(resolved).fileName();
    block->setXref(stored, rbOverlay->isChecked());
    refresh();

    double fac = 1.0;
    bool okF = false;
    fac = factVal->text().toDouble(&okF);
    if (!okF || fac == 0.0) fac = 1.0;

    LC_ActionBlockInsert::AlcoPreset& pr = LC_ActionBlockInsert::alcoPreset();
    pr = LC_ActionBlockInsert::AlcoPreset();
    pr.active = true;
    pr.scaleX = sx->value() * fac;
    pr.scaleY = (uniform->isChecked() ? sx->value() : sy->value()) * fac;
    pr.askScale = scaleOnScreen->isChecked();
    pr.angleDeg = ang->value();
    pr.askAngle = rotOnScreen->isChecked();
    pr.pointOnScreen = ptOnScreen->isChecked();
    pr.px = px->value();
    pr.py = py->value();
    if (message) {
        message(pr.pointOnScreen
                    ? tr("Riferimento \"%1\" allegato. Specificare il punto di inserimento.").arg(block->getName())
                    : tr("Riferimento \"%1\" allegato.").arg(block->getName()));
    }
    if (insertBlock) insertBlock(block);
    pr.active = false;
}
