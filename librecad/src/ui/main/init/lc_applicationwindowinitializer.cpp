/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2025 LibreCAD.org
 Copyright (C) 2025 sand1024

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/
#include "rs_graphic.h"
#include "lc_acadstatusbar.h"
#include "lc_plotters.h"
#include "qc_mdiwindow.h"
#include "lc_viewportentity.h"
#include "lc_layouttabbar.h"
#include <QTabBar>
#include <QToolBar>
#include "lc_applicationwindowinitializer.h"

#include <QTimer>

#include <QApplication>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QToolBar>

#include "lc_action_options_manager.h"
#include "lc_actionfactory.h"
#include "lc_actiongroupmanager.h"
#include "lc_appwindowdialogsinvoker.h"
#include "lc_centralwidget.h"
#include "lc_customstylehelper.h"
#include "lc_defaultactioncontext.h"
#include "lc_gridviewinvoker.h"
#include "lc_infocursorsettingsmanager.h"
#include "lc_lastopenfilesopener.h"
#include "lc_menufactory.h"
#include "lc_optionswidgetsholder.h"
#include "lc_plugininvoker.h"
#include "lc_propertysheetwidget.h"
#include "lc_releasechecker.h"
#include "lc_snapmanager.h"
#include "lc_toolbarfactory.h"
#include "lc_widgetfactory.h"
#include "lc_workspacesinvoker.h"
#include "main.h"
#include "qc_applicationwindow.h"
#include "qc_dialogfactory.h"
#include "qg_actionhandler.h"
#include "qg_commandwidget.h"
#include "qg_graphicview.h"
#include "qg_recentfiles.h"
#include "qg_snaptoolbar.h"
#include "rs_commands.h"
#include "rs_debug.h"
#include "rs_dialogfactory.h"
#include "rs_settings.h"

LC_ApplicationWindowInitializer::LC_ApplicationWindowInitializer(QC_ApplicationWindow *appWindow)
    : LC_AppWindowAware{appWindow} {
}

void LC_ApplicationWindowInitializer::initApplication(){
    m_appWin->m_actionHandler = std::make_unique<QG_ActionHandler>(m_appWin);
    m_appWin->m_dlgHelpr = std::make_unique<LC_AppWindowDialogsInvoker>(m_appWin);
    m_appWin->m_workspacesInvoker = std::make_unique<LC_WorkspacesInvoker>(m_appWin);
    m_appWin->m_gridViewInvoker = std::make_unique<LC_GridViewInvoker>(m_appWin);
    m_appWin->m_infoCursorSettingsManager = std::make_unique<LC_InfoCursorSettingsManager>(m_appWin);
    m_appWin->m_styleHelper = std::make_unique<LC_CustomStyleHelper>(m_appWin);
    m_appWin->m_lastFilesOpener = std::make_unique<LC_LastOpenFilesOpener>(m_appWin);

    initActionGroupManager();
    //accept drop events to open files
    m_appWin->setAcceptDrops(true);
    initDockCorners();
    initIconSize();
    initActionContext();
    initActionFactory();
    initWidgets();
    initToolbars();
    initSnapManager();

    initCentralWidget();
    initMainMenu();
    initDockAndToolbarAreasActions();
    initActionOptionsManager();
    setupActionContextWidgets();
    initPropertySheetWidget();
    initDialogFactory();
    initRecentFilesList();
    m_appWin->ensureXrefDock(); // ALCOCAD: esiste prima del ripristino della disposizione
    m_appWin->initializeDockLayout();
    m_appWin->initSettings();
    loadCmdWidgetVariablesFile();
    initAutoSaveTimer();
    {
        // ALCOCAD: disposizione e impostazioni salvate ogni minuto, cosi'
        // restano anche se il programma si chiude male.
        auto* settingsTimer = new QTimer(m_appWin);
        settingsTimer->setInterval(60000);
        QObject::connect(settingsTimer, &QTimer::timeout, m_appWin, [win = m_appWin]() {
            win->storeSettings();
        });
        settingsTimer->start();
    }
    updateCommandsAlias();
    initPlugins();
    m_appWin->showStatusMessage(qApp->applicationName() + " Ready", 2000);
    initReleaseChecker();
}

void LC_ApplicationWindowInitializer::initSnapManager() const {
    m_appWin->m_snapManager = std::make_unique<LC_SnapManager>(m_appWin->m_snapToolBar);
    m_appWin->m_actionHandler->setSnapManager(m_appWin->m_snapManager.get());
    // ALCOCAD: pulsanti della barra di stato come AutoCAD; la vecchia barra
    // degli snap resta (serve al funzionamento) ma nascosta.
    auto* acadStatus = new LC_AcadStatusBar(m_appWin->m_actionGroupManager.get(),
                                            m_appWin->m_snapManager.get(), m_appWin);
    {
        QC_ApplicationWindow* app = m_appWin;
        acadStatus->cleanScreen = [app]() { app->alcoToggleCleanScreen(); };
        acadStatus->isPaper = [app]() {
            const auto* view = dynamic_cast<const QG_GraphicView*>(app->getCurrentGraphicView());
            const RS_Graphic* graphic = view != nullptr ? view->getGraphic() : nullptr;
            return graphic != nullptr && graphic->shownLayoutHandle() != 0 && view->activePaperViewport() == nullptr;
        };
        acadStatus->sheetText = [app]() {
            const RS_GraphicView* view = app->getCurrentGraphicView();
            const RS_Graphic* graphic = view != nullptr ? view->getGraphic() : nullptr;
            if (graphic == nullptr || graphic->displayedLayoutHandle() == 0) return QString();
            RS_Vector lo, hi;
            graphic->layoutSheetExtents(graphic->displayedLayoutHandle(), lo, hi);
            return lc_acad::sheetName(hi.x - lo.x, hi.y - lo.y);
        };
        acadStatus->pageSetup = [app]() { app->slotPageSetup(); };
        const auto paperView = [app]() { return dynamic_cast<QG_GraphicView*>(app->getCurrentGraphicView()); };
        acadStatus->scales = [paperView]() {
            const auto* view = paperView();
            return lc_acad::drawingScales(view != nullptr ? view->getGraphic() : nullptr);
        };
        acadStatus->viewportScale = [paperView](QString* hint) {
            const auto* view = paperView();
            const LC_ViewportEntity* v = view != nullptr ? view->currentPaperViewport() : nullptr;
            if (v != nullptr && hint != nullptr) *hint = v->scaleHint();
            return v != nullptr ? v->data().scale() : 0.0;
        };
        acadStatus->setViewportScale = [paperView](const lc_acad::Scale& scale) {
            if (auto* view = paperView()) view->modifyPaperViewports([&scale](LC_ViewportEntity* v) {
                v->setScale(scale.factor);
                v->setScaleHint(scale.name);
            });
        };
        acadStatus->viewportLocked = [paperView]() {
            const auto* view = paperView();
            const LC_ViewportEntity* v = view != nullptr ? view->currentPaperViewport() : nullptr;
            return v != nullptr && v->isLocked();
        };
        acadStatus->setViewportLocked = [paperView](const bool on) {
            if (auto* view = paperView()) view->modifyPaperViewports([on](LC_ViewportEntity* v) { v->setLocked(on); });
        };
        acadStatus->toggleModel = [app]() {
            // Come il pulsante MODELLO/CARTA: passa dal modello al primo layout e viceversa.
            if (auto* bar = app->findChild<LC_LayoutTabBar*>()) {
                if (auto* tabs = bar->findChild<QTabBar*>()) {
                    if (tabs->count() > 1)
                        tabs->setCurrentIndex(tabs->currentIndex() == 0 ? 1 : 0);
                }
            }
        };
    }
    auto* statusTb = new QToolBar(QObject::tr("Barra di stato AutoCAD"), m_appWin);
    statusTb->setObjectName("acad_status_toolbar");
    statusTb->setMovable(false);
    statusTb->setFloatable(false);
    // Modello e layout sulla stessa riga dei pulsanti di stato, come in AutoCAD.
    auto* layouts = new LC_LayoutTabBar(statusTb);
    layouts->setObjectName("layoutTabBarHost");
    layouts->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    {
        QC_ApplicationWindow* app = m_appWin;
        QObject::connect(layouts, &LC_LayoutTabBar::tabClicked, app, [app](const std::uint32_t handle) {
            if (QC_MDIWindow* w = app->getCurrentMDIWindow()) w->switchLayout(handle);
        });
        QObject::connect(layouts, &LC_LayoutTabBar::pageSetupRequested, app, [app]() { app->slotPageSetup(); });
        QObject::connect(layouts, &LC_LayoutTabBar::plotRequested, app, [app](const bool preview) { app->openPlotDialog(false, preview); });
    }
    statusTb->addWidget(layouts);
    statusTb->addWidget(acadStatus);
    statusTb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_appWin->addToolBar(Qt::BottomToolBarArea, statusTb);
    if (m_appWin->m_snapToolBar != nullptr) {
        m_appWin->m_snapToolBar->hide();
    }
}

void LC_ApplicationWindowInitializer::initReleaseChecker(){
    auto ownBuildVersion = XSTR(LC_VERSION);
    m_appWin->m_releaseChecker = std::make_unique<LC_ReleaseChecker>( ownBuildVersion,XSTR(LC_PRERELEASE));
    connect(m_appWin->m_releaseChecker.get(), &LC_ReleaseChecker::updatesAvailable, m_appWin, &QC_ApplicationWindow::onNewVersionAvailable);
}

void LC_ApplicationWindowInitializer::initActionGroupManager(){
    m_appWin->m_actionGroupManager = std::make_unique<LC_ActionGroupManager>(m_appWin);
    connect(RS_SETTINGS, &RS_Settings::optionsChanged, m_appWin->m_actionGroupManager.get(), &LC_ActionGroupManager::onOptionsChanged);
}

void LC_ApplicationWindowInitializer::initActionOptionsManager(){
    LC_SnapOptionsWidgetsHolder *snapOptionsHolder = m_appWin->m_snapToolBar->getSnapOptionsHolder();
    m_appWin->m_actionOptionsManager = new LC_ActionOptionsManager(m_appWin, m_appWin->m_toolOptionsToolbar, snapOptionsHolder);
    const LC_OptionsWidgetsHolder* optionsWidgetsHolder = m_appWin->m_actionOptionsManager->getActionOptionWidgetHolder();
    connect(m_appWin, &QC_ApplicationWindow::currentActionIconChanged, optionsWidgetsHolder, &LC_OptionsWidgetsHolder::setCurrentQAction);

    auto* options = m_appWin->m_toolOptionsToolbar;
    auto* command = m_appWin->m_commandWidget;
    connect(options, &QToolBar::visibilityChanged, command, [options, command](bool visible) {
        if (visible || !options->isHidden() || !command->isVisible() || !command->isEnabled() ||
            QApplication::closingDown() || QApplication::activeModalWidget() || QApplication::activePopupWidget()) {
            return;
        }
        // While a menu closes, QApplication can have no focus widget. The window
        // still remembers where the user was typing. Leave other editors alone.
        auto* window = options->window();
        if (auto* active = QApplication::activeWindow(); active && active != window) {
            return;
        }
        auto* focus = window->focusWidget();
        if (focus == options || options->isAncestorOf(focus) ||
            focus == command->leCommand || qobject_cast<QG_GraphicView*>(focus)) {
            command->focusWidget();
        }
    });
}

void LC_ApplicationWindowInitializer::initPropertySheetWidget() {
    const LC_PropertySheetWidget* propertySheetWidget = m_appWin->getPropertySheetWidget();
    connect(m_appWin, &QC_ApplicationWindow::currentActionIconChanged, propertySheetWidget, &LC_PropertySheetWidget::setCurrentQAction);
}

void LC_ApplicationWindowInitializer::initActionFactory() const {
    m_appWin->m_actionFactory = std::make_unique<LC_ActionFactory>(m_appWin, m_appWin->m_actionHandler.get());
    const bool using_theme = LC_GET_ONE_BOOL("Widgets","AllowTheme", false);
    m_appWin->m_actionFactory->initActions(m_appWin->m_actionGroupManager.get(), using_theme);
}

void LC_ApplicationWindowInitializer::initDockCorners() const {
    LC_GROUP("Widgets");
    {
        const bool allowDockNesting = LC_GET_BOOL("DockAllowNested", true);
        const bool verticalTabs = LC_GET_BOOL("DockVerticalTabs", true);
        LC_WidgetFactory::updateDockOptions(m_appWin, allowDockNesting, verticalTabs);
    }
    LC_GROUP_END();

    // make the left and right dock areas dominant
    m_appWin->setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);
    m_appWin->setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    m_appWin->setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
    m_appWin->setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
}


void LC_ApplicationWindowInitializer::initCentralWidget(){
    RS_DEBUG->print("QC_ApplicationWindow::QC_ApplicationWindow: creating LC_CentralWidget");

    const auto central = new LC_CentralWidget(m_appWin);
    m_appWin->setCentralWidget(central);
    m_appWin->m_mdiAreaCAD = central->getMdiArea();
    m_appWin->m_mdiAreaCAD->setDocumentMode(true);

    LC_GROUP("WindowOptions");
    m_appWin->setTabLayout(static_cast<RS2::TabShape>(LC_GET_INT("TabShape", RS2::Rounded)),
                 static_cast<RS2::TabPosition>(LC_GET_INT("TabPosition", RS2::North)));
    LC_GROUP_END();

    const bool tabMode = LC_GET_ONE_BOOL("Startup", "TabMode", true);
    if (tabMode) {
        m_appWin->setupCADAreaTabbar();
    }

    connect(m_appWin->m_mdiAreaCAD, &QMdiArea::subWindowActivated, m_appWin, &QC_ApplicationWindow::slotWindowActivated);

    // This event filter allows sending key events to the command widget, therefore, no
    // need to activate the command widget before typing commands.
    // Since this nice feature causes a bug of lost key events when the command widget is on
    // a screen different from the main window, disabled for the time being
    // send key events for mdiAreaCAD to command widget by default
    m_appWin->m_mdiAreaCAD->installEventFilter(m_appWin->m_commandWidget);

    connect(m_appWin->getAction("FileClose"), &QAction::triggered, m_appWin->m_mdiAreaCAD, &QMdiArea::closeActiveSubWindow);
}

void LC_ApplicationWindowInitializer::initIconSize() const {
    LC_GROUP("Widgets");
    {
        const bool hasCustomIconSize = LC_GET_BOOL("AllowToolbarIconSize", false);
        if (hasCustomIconSize) {
            const int iconSize = LC_GET_INT("ToolbarIconSize", 24);
            m_appWin->setIconSize(QSize(iconSize, iconSize));
        }
    }
    LC_GROUP_END();
}

void LC_ApplicationWindowInitializer::loadCmdWidgetVariablesFile() const {
    const auto commandFile = LC_GET_ONE_STR("Paths","VariableFile", "");
    if (!commandFile.isEmpty()) {
        m_appWin->m_commandWidget->leCommand->readCommandFile(commandFile);
    }
}

void LC_ApplicationWindowInitializer::initDockAndToolbarAreasActions() const {
    m_appWin->m_dockAreasToggleActions.left = m_appWin->getAction("LeftDockAreaToggle");
    m_appWin->m_dockAreasToggleActions.right = m_appWin->getAction("RightDockAreaToggle");
    m_appWin->m_dockAreasToggleActions.top = m_appWin->getAction("TopDockAreaToggle");
    m_appWin->m_dockAreasToggleActions.bottom = m_appWin->getAction("BottomDockAreaToggle");
    m_appWin->m_dockAreasToggleActions.floating = m_appWin->getAction("FloatingDockwidgetsToggle");

    m_appWin->m_toolbarAreasToggleActions.left = m_appWin->getAction("LeftTBAreaToggle");
    m_appWin->m_toolbarAreasToggleActions.right = m_appWin->getAction("RightTBAreaToggle");
    m_appWin->m_toolbarAreasToggleActions.top = m_appWin->getAction("TopTBAreaToggle");
    m_appWin->m_toolbarAreasToggleActions.bottom = m_appWin->getAction("BottomTBAreaToggle");
    // m_appWin->m_toolbarAreasToggleActions.floating = m_appWin->getAction("FloatingDockwidgetsToggle");
}

void LC_ApplicationWindowInitializer::initMainMenu() const {
    m_appWin->m_menuFactory = std::make_unique<LC_MenuFactory>(m_appWin);
    m_appWin->m_menuFactory->createMainMenu(m_appWin->menuBar());
}

void LC_ApplicationWindowInitializer::updateCommandsAlias(){
    RS_COMMANDS->updateAlias();
}

void LC_ApplicationWindowInitializer::initRecentFilesList() const {
    m_appWin->m_recentFilesList = new QG_RecentFiles(m_appWin, 9);
    m_appWin->m_recentFilesList->addFiles(m_appWin->m_menuFactory->getRecentFilesMenu());
}

void LC_ApplicationWindowInitializer::initDialogFactory() const {
    LC_SnapOptionsWidgetsHolder *snapOptionsHolder = m_appWin->m_snapToolBar->getSnapOptionsHolder();
    const auto factory = new QC_DialogFactory(m_appWin, m_appWin->m_toolOptionsToolbar, snapOptionsHolder);
    RS_DialogFactory::instance()->setFactoryObject(factory);
    m_appWin->m_dialogFactory = factory;

    // fixme - sand - temporary setters, remove later
    factory->set_command_widget(m_appWin->m_commandWidget);
    factory->set_rel_zero_coordinates_widget(m_appWin->m_relativeZeroCoordinatesWidget);
    factory->set_selection_widget(m_appWin->m_selectionWidget);
}

void LC_ApplicationWindowInitializer::initWidgets() const {
    LC_WidgetFactory widgetFactory(m_appWin);
    widgetFactory.initWidgets();
}

void LC_ApplicationWindowInitializer::initToolbars() const {
    LC_ToolbarFactory toolbarFactory(m_appWin);
    toolbarFactory.initToolBars();
}

void LC_ApplicationWindowInitializer::initPlugins(){
    m_appWin->m_pluginInvoker = std::make_unique<LC_PluginInvoker>(m_appWin, m_appWin->m_actionContext);
    m_appWin->m_pluginInvoker->loadPlugins();
}

void LC_ApplicationWindowInitializer::initAutoSaveTimer() const {
    const bool allowAutoSave = LC_GET_ONE_BOOL("Defaults", "AutoBackupDocument", true);
    m_appWin->startAutoSaveTimer(allowAutoSave);
}

/**
 * NOTE: potentially, the main application window may represent implementation of ActionContext instead of
 * LC_DefaultActionContext. Thinks whether this is practical..
 */
void LC_ApplicationWindowInitializer::initActionContext() const {
    const auto actionHandler = m_appWin->m_actionHandler.get();
    const auto action_context = new LC_DefaultActionContext(actionHandler);
    m_appWin->m_actionContext = action_context;
    actionHandler->setActionContext(action_context);
}

void LC_ApplicationWindowInitializer::setupActionContextWidgets() const {
    m_appWin->m_actionContext->setActionOptionsManager(m_appWin->m_actionOptionsManager);
    m_appWin->m_actionContext->setCommandWidget(m_appWin->m_commandWidget);
    m_appWin->m_actionContext->setCoordinateWidget(m_appWin->m_coordinateWidget);
    m_appWin->m_actionContext->setMouseWidget(m_appWin->m_mouseWidget);
    m_appWin->m_actionContext->setStatusBarManager(m_appWin->m_statusbarManager);
    m_appWin->m_actionContext->setPropertySheetWidget(m_appWin->m_propertySheetWidget);
}
