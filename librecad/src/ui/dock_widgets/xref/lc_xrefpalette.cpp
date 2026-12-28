// ALCOCAD - tavolozza "Riferimenti esterni" (comando XRIF), come in AutoCAD.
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
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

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
                             tr("Data"), tr("Percorso salvato")});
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
        for (const QString& c : m_changed) sig += QStringLiteral("#") + c;
        if (sig == m_lastSig && m_tree->topLevelItemCount() > 0) return;
        m_lastSig = sig;
    }
    const QString keep = m_tree->currentItem() ? m_tree->currentItem()->data(0, Qt::UserRole).toString() : QString();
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
        if (b->getName() == keep) m_tree->setCurrentItem(it);
    }
    for (int c = 0; c < 4; ++c) m_tree->resizeColumnToContents(c);
    updateWatcher();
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

void LC_XrefPalette::attachDwg() {
    RS_Graphic* g = currentGraphic ? currentGraphic() : nullptr;
    if (g == nullptr) return;
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Seleziona file di riferimento"),
        g->getFilename().isEmpty() ? QString() : QFileInfo(g->getFilename()).absolutePath(),
        tr("Disegni (*.dwg *.dxf)"));
    if (file.isEmpty()) return;
    if (QFileInfo(file).absoluteFilePath() == QFileInfo(g->getFilename()).absoluteFilePath()) {
        QMessageBox::warning(this, tr("Allega"), tr("Un disegno non puo' fare riferimento a se stesso."));
        return;
    }
    // Nome come in AutoCAD: il nome del file senza estensione.
    QString name = QFileInfo(file).completeBaseName();
    RS_Block* existing = g->findBlock(name);
    if (existing != nullptr && !existing->isXref()) {
        int n = 1;
        while (g->findBlock(name + QStringLiteral("_") + QString::number(n)) != nullptr) ++n;
        name += QStringLiteral("_") + QString::number(n);
        existing = nullptr;
    }
    QStringList types{tr("Allega"), tr("Sovrapponi")};
    bool okType = false;
    const QString type = QInputDialog::getItem(this, tr("Allega riferimento esterno"),
                                               tr("Nome: %1\nTipo di riferimento:").arg(name), types, 0, false, &okType);
    if (!okType) return;
    RS_Block* block = existing;
    if (block == nullptr) {
        block = new RS_Block(g, RS_BlockData(name, RS_Vector(0.0, 0.0), false));
        if (!g->addBlock(block)) return;
    }
    // Percorso relativo se il disegno corrente e' gia' salvato, come AutoCAD.
    QString stored = file;
    if (!g->getFilename().isEmpty())
        stored = QDir(QFileInfo(g->getFilename()).absolutePath()).relativeFilePath(file);
    block->setXref(stored, type == types.at(1));
    if (!RS_FilterDXFRW::reloadXref(g, block, g->getFilename())) {
        // Prova con il percorso completo.
        block->setXref(file, type == types.at(1));
        RS_FilterDXFRW::reloadXref(g, block, g->getFilename());
    }
    refresh();
    if (block->xrefStatus() != 1) {
        QMessageBox::warning(this, tr("Allega"), tr("Impossibile leggere il file:\n%1").arg(file));
        return;
    }
    if (message) message(tr("Riferimento \"%1\" allegato. Specificare il punto di inserimento.").arg(name));
    if (insertBlock) insertBlock(block);
}
