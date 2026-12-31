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
    m_tabBar->setDrawBase(true);
    m_tabBar->setMovable(false);
    m_tabBar->setObjectName("layoutTabBar");

    connect(m_tabBar, &QTabBar::tabBarClicked,
            this, &LC_LayoutTabBar::onTabBarClicked);
    // ALCOCAD: menu del tasto destro sulle schede: nuovo, rinomina, elimina.
    m_tabBar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabBar, &QTabBar::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (m_graphic == nullptr) return;
        const int index = m_tabBar->tabAt(pos);
        const std::uint32_t handle = (index >= 0 && static_cast<std::size_t>(index) < m_handlesByIndex.size())
                                         ? m_handlesByIndex[static_cast<std::size_t>(index)] : 0;
        QMenu menu(this);
        QAction* add = menu.addAction(tr("Nuovo layout"));
        add->setEnabled(m_graphic->canAddLayout());
        QAction* rename = nullptr;
        QAction* remove = nullptr;
        if (handle != 0 && handle != kNewLayoutTab) {
            rename = menu.addAction(tr("Rinomina"));
            remove = menu.addAction(tr("Elimina"));
        }
        QAction* chosen = menu.exec(m_tabBar->mapToGlobal(pos));
        if (chosen == add) {
            createLayout();
        } else if (chosen != nullptr && chosen == rename) {
            const LC_Layout* layout = m_graphic->findLayout(handle);
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Rinomina layout"), tr("Nome del layout:"),
                QLineEdit::Normal, layout ? QString::fromStdString(layout->name) : QString(), &ok).trimmed();
            if (ok && !name.isEmpty()) {
                m_graphic->renameLayout(handle, name);
                rebuildTabs();
            }
        } else if (chosen != nullptr && chosen == remove) {
            if (QMessageBox::question(this, tr("Elimina layout"),
                    tr("Eliminare il layout e tutto il suo contenuto?")) == QMessageBox::Yes) {
                if (!m_graphic->removeLayout(handle)) {
                    QMessageBox::information(this, tr("Elimina layout"),
                                             tr("Il disegno deve avere almeno un layout."));
                }
                emit tabClicked(m_graphic->shownLayoutHandle());
                rebuildTabs();
            }
        }
    });

    m_pollTimer->setInterval(kLayoutPollIntervalMs);
    connect(m_pollTimer, &QTimer::timeout,
            this, &LC_LayoutTabBar::refreshFromGraphic);
}

LC_LayoutTabBar::~LC_LayoutTabBar() = default;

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
    if (count == m_lastLayoutCount && active == m_lastActiveHandle) {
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