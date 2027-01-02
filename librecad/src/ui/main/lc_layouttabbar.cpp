/*******************************************************************************
 *
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD (librecad.org)
 * Copyright (C) 2026 Dongxu Li (github.com/dxli)
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 ******************************************************************************/

#include "lc_layouttabbar.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QVBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>

#include <algorithm>

#include <QEvent>
#include <QHBoxLayout>
#include <QString>
#include <QTabBar>
#include <QTimer>

#include "lc_plotters.h"
#include "rs_graphic.h"

namespace {
/// Polling interval (ms) used to pick up layout additions/removals from
/// RS_FilterDXFRW::addLayout via the live view RS_Graphic::layouts().  A
/// formal observer interface is deferred to PR 10b — the poll cadence is
/// low enough to be invisible to the user and only does work when the
/// layout count or active handle actually changed.
constexpr int kLayoutPollIntervalMs = 500;
}  // namespace

LC_LayoutTabBar::LC_LayoutTabBar(QWidget* parent)
    : QWidget(parent),
      m_tabBar(new QTabBar(this)),
      m_pollTimer(new QTimer(this)) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_tabBar);
    setLayout(layout);

    m_tabBar->setShape(QTabBar::RoundedSouth);
    m_tabBar->setExpanding(false);
    m_tabBar->setUsesScrollButtons(true);
    m_tabBar->setMinimumWidth(160);
    layout->addStretch(1);
    m_tabBar->setDrawBase(true);
    m_tabBar->setMovable(false);
    m_tabBar->setObjectName("layoutTabBar");

    connect(m_tabBar, &QTabBar::tabBarClicked,
            this, &LC_LayoutTabBar::onTabBarClicked);
    // ALCOCAD: menu del tasto destro sulle schede: nuovo, rinomina, elimina.
    m_tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabBar, &QTabBar::customContextMenuRequested, this, &LC_LayoutTabBar::showMenu);
    // Doppio clic: rinomina, come in AutoCAD.
    connect(m_tabBar, &QTabBar::tabBarDoubleClicked, this, [this](const int index) {
        if (index > 0 && static_cast<std::size_t>(index) < m_handlesByIndex.size()) renameLayout(m_handlesByIndex[static_cast<std::size_t>(index)]);
    });

    m_pollTimer->setInterval(kLayoutPollIntervalMs);
    connect(m_pollTimer, &QTimer::timeout,
            this, &LC_LayoutTabBar::refreshFromGraphic);
}

LC_LayoutTabBar::~LC_LayoutTabBar() = default;

std::vector<std::uint32_t> LC_LayoutTabBar::paperHandles() const {
    std::vector<std::uint32_t> result;
    for (const std::uint32_t h : m_handlesByIndex) {
        if (h != 0 && h != kNewLayoutTab) result.push_back(h);
    }
    return result;
}

QString LC_LayoutTabBar::sheetsText() const {
    QString text;
    if (m_graphic == nullptr) return text;
    for (const std::uint32_t h : paperHandles()) {
        RS_Vector lo, hi;
        m_graphic->layoutSheetExtents(h, lo, hi);
        text += QStringLiteral("%1x%2;").arg(hi.x - lo.x).arg(hi.y - lo.y);
    }
    return text;
}

void LC_LayoutTabBar::showMenu(const QPoint& pos) {
    if (m_graphic == nullptr) return;
    const int index = m_tabBar->tabAt(pos);
    const std::uint32_t handle = index >= 0 && static_cast<std::size_t>(index) < m_handlesByIndex.size()
                                     ? m_handlesByIndex[static_cast<std::size_t>(index)] : 0;
    const bool paper = handle != 0 && handle != kNewLayoutTab;
    // Come AutoCAD: il tasto destro porta sulla scheda.
    if (index >= 0 && handle != kNewLayoutTab && handle != m_graphic->displayedLayoutHandle()) {
        emit tabClicked(handle);
        m_tabBar->setCurrentIndex(index);
    }
    QMenu menu(this);
    connect(menu.addAction(tr("Nuovo layout")), &QAction::triggered, this, [this]() { createLayout(); });
    menu.actions().last()->setEnabled(m_graphic->canAddLayout());
    if (paper) {
        connect(menu.addAction(tr("Elimina")), &QAction::triggered, this, [this, handle]() {
            if (QMessageBox::question(this, tr("Elimina layout"), tr("Eliminare il layout e tutto il suo contenuto?")) != QMessageBox::Yes) return;
            emit tabClicked(0);
            if (!m_graphic->removeLayout(handle)) {
                QMessageBox::information(this, tr("Elimina layout"), tr("Il disegno deve avere almeno un layout."));
            }
            rebuildTabs();
        });
        connect(menu.addAction(tr("Rinomina")), &QAction::triggered, this, [this, handle]() { renameLayout(handle); });
        connect(menu.addAction(tr("Sposta o copia...")), &QAction::triggered, this, [this, handle]() { moveOrCopy(handle); });
        menu.addSeparator();
        connect(menu.addAction(tr("Imposta pagina...")), &QAction::triggered, this, [this]() { emit pageSetupRequested(); });
    }
    menu.addSeparator();
    connect(menu.addAction(tr("Stampa...")), &QAction::triggered, this, [this]() { emit plotRequested(false); });
    connect(menu.addAction(tr("Anteprima di stampa")), &QAction::triggered, this, [this]() { emit plotRequested(true); });
    menu.exec(m_tabBar->mapToGlobal(pos));
}

void LC_LayoutTabBar::renameLayout(const std::uint32_t handle) {
    const LC_Layout* layout = m_graphic != nullptr ? m_graphic->findLayout(handle) : nullptr;
    if (layout == nullptr) return;
    bool ok = false;
    const QString old = QString::fromStdString(layout->name);
    const QString name = QInputDialog::getText(this, tr("Rinomina layout"), tr("Nome del layout:"), QLineEdit::Normal, old, &ok).trimmed();
    if (!ok || name.isEmpty() || name == old) return;
    for (const auto& other : m_graphic->layouts()) {
        if (other.handle != handle && QString::fromStdString(other.name).compare(name, Qt::CaseInsensitive) == 0) {
            QMessageBox::information(this, tr("Rinomina layout"), tr("Esiste già un layout di nome \"%1\".").arg(name));
            return;
        }
    }
    m_graphic->renameLayout(handle, name);
    rebuildTabs();
}

void LC_LayoutTabBar::moveOrCopy(const std::uint32_t handle) {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Sposta o copia"));
    auto* column = new QVBoxLayout(&dialog);
    column->addWidget(new QLabel(tr("Prima del layout:"), &dialog));
    auto* list = new QListWidget(&dialog);
    const std::vector<std::uint32_t> handles = paperHandles();
    for (const std::uint32_t h : handles) {
        const LC_Layout* layout = m_graphic->findLayout(h);
        list->addItem(layout != nullptr ? QString::fromStdString(layout->name) : QString());
    }
    list->addItem(tr("(sposta alla fine)"));
    list->setCurrentRow(list->count() - 1);
    column->addWidget(list);
    auto* copy = new QCheckBox(tr("Crea una copia"), &dialog);
    column->addWidget(copy);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    column->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    std::uint32_t moved = handle;
    if (copy->isChecked()) {
        // Nome di AutoCAD: "A1 (2)".
        const QString base = QString::fromStdString(m_graphic->findLayout(handle)->name);
        QString name;
        for (int n = 2;; ++n) {
            name = QStringLiteral("%1 (%2)").arg(base).arg(n);
            if (std::none_of(m_graphic->layouts().begin(), m_graphic->layouts().end(), [&name](const LC_Layout& l) {
                    return QString::fromStdString(l.name).compare(name, Qt::CaseInsensitive) == 0; })) break;
        }
        emit tabClicked(0);
        moved = m_graphic->copyLayout(handle, name);
        if (moved == 0) return;
    }
    const std::size_t before = static_cast<std::size_t>(std::max(0, list->currentRow()));
    std::vector<std::uint32_t> order;
    for (std::size_t i = 0; i <= handles.size(); ++i) {
        if (i == before) order.push_back(moved);
        if (i < handles.size() && handles[i] != moved) order.push_back(handles[i]);
    }
    m_graphic->orderLayouts(order);
    emit tabClicked(moved);
    rebuildTabs();
}

void LC_LayoutTabBar::createLayout() {
    if (m_graphic == nullptr || !m_graphic->canAddLayout()) return;
    const std::uint32_t handle = m_graphic->addNewLayout(m_graphic->nextLayoutName());
    m_graphic->setModified(true);
    rebuildTabs();
    emit tabClicked(handle);
    rebuildTabs();
}

void LC_LayoutTabBar::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        rebuildTabs();
    }
}

void LC_LayoutTabBar::setGraphic(RS_Graphic* graphic) {
    if (m_graphic == graphic) {
        return;
    }
    m_graphic = graphic;
    m_lastLayoutCount = 0;
    m_lastActiveHandle = 0;
    rebuildTabs();
    if (m_graphic != nullptr) {
        m_pollTimer->start();
    } else {
        m_pollTimer->stop();
    }
}

void LC_LayoutTabBar::refreshFromGraphic() {
    if (m_graphic == nullptr) {
        return;
    }
    const std::size_t count = m_graphic->layouts().size();
    const std::uint32_t active = m_graphic->displayedLayoutHandle();
    if (count == m_lastLayoutCount && active == m_lastActiveHandle && sheetsText() == m_lastSheets) {
        return;
    }
    rebuildTabs();
}

void LC_LayoutTabBar::rebuildTabs() {
    // Detach the click handler while we mutate the tab bar so the
    // re-population doesn't trigger a spurious tabClicked signal.
    QSignalBlocker blocker(m_tabBar);
    while (m_tabBar->count() > 0) {
        m_tabBar->removeTab(0);
    }
    m_handlesByIndex.clear();

    if (m_graphic == nullptr) {
        setVisible(false);
        return;
    }
    const auto& layouts = m_graphic->layouts();
    m_lastLayoutCount = layouts.size();
    m_lastActiveHandle = m_graphic->displayedLayoutHandle();

    // ALCOCAD: come AutoCAD c'e' sempre almeno un layout (Layout1),
    // anche nei disegni nuovi o nei DXF che non ne hanno.
    bool hasPaper = false;
    for (const auto& layout : layouts) {
        if (!m_graphic->isModelLayout(layout)) {
            hasPaper = true;
            break;
        }
    }
    if (!hasPaper && m_graphic->canAddLayout()) {
        const bool wasModified = m_graphic->isModified();
        m_graphic->addNewLayout(m_graphic->nextLayoutName());
        m_graphic->setModified(wasModified);
        m_lastLayoutCount = m_graphic->layouts().size();
    }
    setVisible(true);

    // AutoCAD shows the Model tab first.  LibreCAD's modelspace isn't
    // represented as a LayoutRecord (it lives on the BLOCK_RECORD side),
    // so synthesize a fixed first tab with handle == 0 — clicking it
    // calls setActiveLayoutHandle(0) which falls back to legacy margins
    // via activeLayoutMargins().
    m_tabBar->addTab(tr("Model"));
    m_handlesByIndex.push_back(0);

    // Sort paper-space layouts by tabOrder (AutoCAD convention).  The
    // backing storage isn't pre-sorted by the reader — addLayout pushes
    // in import order — so the UI takes responsibility for the visible
    // ordering here.  Stable sort keeps the import order as a tiebreaker.
    std::vector<const LC_Layout*> sorted;
    sorted.reserve(layouts.size());
    for (const auto& layout : layouts) {
        // ALCOCAD: il layout "Model" è già la prima scheda.
        if (m_graphic->isModelLayout(layout)) {
            continue;
        }
        sorted.push_back(&layout);
    }
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const LC_Layout* a, const LC_Layout* b) {
                         return a->tabOrder < b->tabOrder;
                     });

    for (const LC_Layout* layout : sorted) {
        const QString name = layout->name.empty()
            ? tr("(unnamed)")
            : QString::fromStdString(layout->name);
        m_tabBar->addTab(name);
        m_handlesByIndex.push_back(layout->handle);
        // Il formato del foglio si legge fermandosi sulla scheda.
        RS_Vector lo, hi;
        m_graphic->layoutSheetExtents(layout->handle, lo, hi);
        m_tabBar->setTabToolTip(m_tabBar->count() - 1, tr("%1\nFoglio: %2\nPlotter: %3\nStile di stampa: %4")
            .arg(name, lc_acad::sheetName(hi.x - lo.x, hi.y - lo.y),
                 layout->printerConfig.empty() ? tr("Nessuno") : QString::fromStdString(layout->printerConfig),
                 layout->currentStyleSheet.empty() ? tr("Nessuno") : QString::fromStdString(layout->currentStyleSheet)));
    }

    // ALCOCAD: scheda "+" per un nuovo layout, come in AutoCAD.
    if (m_graphic->canAddLayout()) {
        m_tabBar->addTab(QStringLiteral("+"));
        m_tabBar->setTabToolTip(m_tabBar->count() - 1, tr("Nuovo layout"));
        m_handlesByIndex.push_back(kNewLayoutTab);
    }

    // Highlight the shown layout — find its position in the rebuilt list.
    const std::uint32_t active = m_graphic->displayedLayoutHandle();
    int activeIndex = 0;
    for (std::size_t i = 0; i < m_handlesByIndex.size(); ++i) {
        if (m_handlesByIndex[i] == active) {
            activeIndex = static_cast<int>(i);
            break;
        }
    }
    m_tabBar->setCurrentIndex(activeIndex);
    m_lastSheets = sheetsText();
}

void LC_LayoutTabBar::onTabBarClicked(int index) {
    if (m_graphic == nullptr) {
        return;
    }
    if (index < 0 || static_cast<std::size_t>(index) >= m_handlesByIndex.size()) {
        return;
    }
    const std::uint32_t handle = m_handlesByIndex[static_cast<std::size_t>(index)];
    if (handle == kNewLayoutTab) {
        createLayout();
        return;
    }
    // ALCOCAD: cambiare scheda mostra il layout senza modificare il disegno.
    emit tabClicked(handle);
    m_lastActiveHandle = m_graphic->displayedLayoutHandle();
}