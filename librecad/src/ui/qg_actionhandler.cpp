/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2015 A. Stebich (librecad@mail.lordofbikes.de)
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include <QKeyEvent>
#include "qg_graphicview.h"
#include "lc_viewportentity.h"
#include "rs_actionselectbase.h"
#include "qg_actionhandler.h"
#include "lc_acadaliases.h"

#include "lc_action.h"
#include "lc_actionhandlerfactory.h"
#include "lc_defaultactioncontext.h"
#include "lc_graphicviewport.h"
#include "lc_snapmanager.h"
#include "qc_applicationwindow.h"
#include <QHash>
#include "rs_actionlayerstogglelock.h"
#include "rs_commandevent.h"
#include "rs_commands.h"
#include "rs_debug.h"
#include "rs_dialogfactory.h"
#include "rs_graphic.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_graphicview.h"
#include "rs_settings.h"

/**
 * Constructor
 */
QG_ActionHandler::QG_ActionHandler(QC_ApplicationWindow* parent)
    : QObject(parent) {
}

void QG_ActionHandler::killAllActions() const {
    if (m_view != nullptr) {
        m_view->killAllActions();
    }
}

/**
 * @return Current action or nullptr.
 */
RS_ActionInterface* QG_ActionHandler::getCurrentAction() const {
    if (m_view != nullptr) {
        return m_view->getCurrentAction();
    }
    return nullptr;
}

// fixme - sand - initial implementation of command promotion. ADD: 1) support of command aliases 2) notification type? 3) Stats for future displaying the user?
void QG_ActionHandler::promoteCommandIfNeeded(const RS2::ActionType id) const {
    const auto sndr = sender();
    const auto action = dynamic_cast<LC_Action*>(sndr);
    if (action != nullptr) {
        const bool actionInvokedViaShortcut = action->isInvokedViaShortcut();
        if (actionInvokedViaShortcut) {
            // shortcut is assigned to action, nothing to do (yet later we may note this fact!)
        }
        else{
            // unefficient way, invocation from UI. Promote command, if it is allowed
            const bool promoteCommands = LC_GET_ONE_BOOL("CommandsPromotion", "PromoteCommands", true);
            if (promoteCommands) {
                // fixme - sand - more details are needed (like aliases)
                // ALCOCAD: come AutoCAD, "Comando: LINEA" col nome italiano
                QString acadName;
                for (const auto& group : lc_acad::g_acadAliases) {
                    if (group.action == id && group.names.size() > 0) {
                        acadName = QString::fromUtf8(*group.names.begin()).toUpper();
                        break;
                    }
                }
                const QString command = acadName.isEmpty() ? RS_COMMANDS->getCommandForAction(id) : acadName;
                if (!command.isEmpty()) {
                    QC_ApplicationWindow::getAppWindow()->commandMessage(QObject::tr("Comando: %1").arg(command));
                }
            }
        }
    }
    else {
        // action is invoked via command, nothing to do
        // LC_ERR << "FROM CMD";
    }
}

/**
 * Sets current action.
 *
 * @return Pointer to the created action or nullptr.
 */
std::shared_ptr<RS_ActionInterface> QG_ActionHandler::setCurrentAction(const RS2::ActionType id, void* data) const {
    RS_DEBUG->print("QG_ActionHandler::setCurrentAction()");
    RS_DEBUG->print("QC_ActionHandler::setCurrentAction: view = %p, document = %p", m_view, m_document);

    // only global options are allowed without a document:
    if (m_view == nullptr || m_document == nullptr) {
        RS_DEBUG->print(RS_Debug::D_WARNING, "QG_ActionHandler::setCurrentAction: graphic view or document is nullptr");
        return nullptr;
    }

    promoteCommandIfNeeded(id);

    std::shared_ptr<RS_ActionInterface> a = createActionInstance(id, data);

    if (a != nullptr) {
        m_view->setCurrentAction(a);
        // ALCOCAD: anche i comandi avviati dalla barra si possono ripetere con Invio/Spazio.
        // Come AutoCAD si ripetono solo i comandi veri (disegno, modifica,
        // quote...): non selezioni, zoom o comandi istantanei.
        bool repeatable = false;
        for (const auto& group : lc_acad::g_acadAliases) {
            if (group.action == id) { repeatable = true; break; }
        }
        if (repeatable && id != RS2::ActionEditUndo && id != RS2::ActionEditRedo &&
            id != RS2::ActionSelectAll && id != RS2::ActionDeselectAll) {
            m_lastCommandAction = id;
        }
    }

    RS_DEBUG->print("QG_ActionHandler::setCurrentAction(): OK");
    return a;
}

void QG_ActionHandler::setSnapManager(LC_SnapManager* snapManager) {
    m_snapManager = snapManager;
}

std::shared_ptr<RS_ActionInterface> QG_ActionHandler::createActionInstance(const RS2::ActionType id, void* data) const {
    return LC_ActionsHandlerFactory::createActionInstance(id, m_actionContext, data);
}

/**
 * @return Available commands of the application or the current action.
 */
QStringList QG_ActionHandler::getAvailableCommands() const {
    RS_ActionInterface* currentAction = getCurrentAction();

    if (currentAction != nullptr) {
        return currentAction->getAvailableCommands();
    }
    QStringList cmd;
    cmd += "line";
    cmd += "rectangle";
    return cmd;
}

/**
 * Launches the command represented by the given keycode if possible.
 *
 * @return true: the command was recognized.
 *         false: the command is not known and was probably intended for a
 *            running action.
 */
bool QG_ActionHandler::keycode(const QString& code) const {
    RS_DEBUG->print("QG_ActionHandler::keycode()");

    // keycode for new action:
    const RS2::ActionType type = RS_COMMANDS->keycodeToAction(code);
    if (type != RS2::ActionNone) {
        const bool result = m_snapManager->tryToProcessSnapActions(type);
        if (!result) {
            setCurrentAction(type);
            m_lastCommandAction = type;
            return true;
        }
    }
    return false;
}

/**
 * Launches the given command if possible.
 *
 * @return true: the command was recognized.
 *         false: the command is not known and was probably intended for a
 *            running action.
 */
bool QG_ActionHandler::command(const QString& cmd) const {
    if (m_view == nullptr) {
        return false;
    }

    if (cmd.isEmpty()) {
        // ALCOCAD: come in AutoCAD, Invio a vuoto senza comandi attivi ripete l'ultimo comando.
        const RS_ActionInterface* current = getCurrentAction();
        const bool idle = current == nullptr || current->rtti() == RS2::ActionDefault;
        if (idle && m_lastCommandAction != RS2::ActionNone) {
            bool startInLineMode = m_lastCommandAction == RS2::ActionDrawPolyline;
            setCurrentAction(m_lastCommandAction, startInLineMode ? &startInLineMode : nullptr);
            return true;
        }
        if (!idle) {
            // ALCOCAD: come in AutoCAD, Invio/Spazio a vuoto durante un comando
            // conferma la selezione oppure chiude il comando tenendo quanto fatto.
            if (RS_ActionInterface* cur = m_view->getCurrentAction(); cur != nullptr && cur->acadEnter()) {
                return true;
            }
            for (int guard = 0; guard < 6 && m_view->hasAction(); ++guard) {
                RS_ActionInterface* cur = m_view->getCurrentAction();
                if (cur == nullptr || cur->rtti() == RS2::ActionDefault) {
                    break;
                }
                if (dynamic_cast<RS_ActionSelectBase*>(cur) != nullptr) {
                    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                    m_view->RS_GraphicView::keyPressEvent(&enter);
                    break;
                }
                m_view->back(Qt::NoModifier);
            }
            m_view->redraw();
            return true;
        }
        if (LC_GET_BOOL("Keyboard/ToggleFreeSnapOnSpace")) {
            RS_DEBUG->print("QG_ActionHandler::command: toggle Snap Free: begin");
            const bool isSnappingFree = m_snapManager->toggleTemporarySnapFree();
            RS_DIALOGFACTORY->commandMessage(isSnappingFree?
                                                 tr("Spacebar: restored snapping mode to normal")
                                               : tr("Spacebar: temporarily set snapping mode to free snapping"));

            RS_DEBUG->print("QG_ActionHandler::command: toggle Snap Free: OK");
        }
        return true;
    }

    RS_DEBUG->print("QG_ActionHandler::command: %s", cmd.toLatin1().data());
    const QString c = cmd.toLower().trimmed();
    if (RS_Commands::matchesLocalizedCommand(c, "escape", "escape, go back from action steps",
                                              "QG_ActionHandler")) {
        m_view->back(Qt::KeyboardModifier::NoModifier);
        RS_DEBUG->print("QG_ActionHandler::command: back");
        return true;
    }

    // fixme - visual snap - command to clean/remove last?

    // ALCOCAD: opzioni di ZOOM come in AutoCAD (Z, poi E = estensioni, P = precedente, T = tutto).
    if (const RS_ActionInterface* current = getCurrentAction();
        current != nullptr && current->rtti() == RS2::ActionZoomWindow) {
        if (c == "e" || c == "_e" || c == "estensioni" || c == "t" || c == "tutto" || c == "_a") {
            m_view->killAllActions();
            setCurrentAction(RS2::ActionZoomAuto);
            return true;
        }
        if (c == "p" || c == "_p" || c == "precedente") {
            m_view->killAllActions();
            setCurrentAction(RS2::ActionZoomPrevious);
            return true;
        }
    }

    // pass command on to running action:
    RS_CommandEvent commandEvent(cmd);

    RS_DEBUG->print("QG_ActionHandler::command: trigger command event in graphic view");
    m_view->commandEvent(&commandEvent);

    // if the current action can't deal with the command,
    //   it might be intended to launch a new command
    //    std::cout<<"QG_ActionHandler::command(): e.isAccepted()="<<e.isAccepted()<<std::endl;
    if (!commandEvent.isAccepted()) {
        // ALCOCAD: comandi di file di AutoCAD (SALVA, SALVACOME, APRI, NUOVO,
        // CHIUDI, STAMPA) e LAYOUT per un nuovo layout.
        static const QHash<QString, QString> fileCommands = {
            {"salva", "FileSave"}, {"_qsave", "FileSave"}, {"qsave", "FileSave"}, {"_save", "FileSave"},
            {"salvarapido", "FileSave"}, {"salvacome", "FileSaveAs"}, {"salvaconnome", "FileSaveAs"},
            {"_saveas", "FileSaveAs"}, {"saveas", "FileSaveAs"}, {"apri", "FileOpen"}, {"_open", "FileOpen"},
            {"open", "FileOpen"}, {"nuovo", "FileNew"}, {"_new", "FileNew"}, {"_qnew", "FileNew"},
            {"chiudi", "FileClose"}, {"_close", "FileClose"}, {"stampa", "FilePrint"}, {"_plot", "FilePrint"},
            {"plot", "FilePrint"}, {"anteprima", "FilePrintPreview"}, {"_preview", "FilePrintPreview"}, {"esportapdf", "FilePrintPDF"},
            {"impostapag", "FilePageSetup"}, {"opzioni", "OptionsGeneral"}, {"_options", "OptionsGeneral"}, {"options", "OptionsGeneral"}, {"_pagesetup", "FilePageSetup"}, {"pagesetup", "FilePageSetup"},
            {"dimstile", "DimStyles"}, {"stiledim", "DimStyles"}, {"_dimstyle", "DimStyles"}, {"dimstyle", "DimStyles"},
            {"dst", "DimStyles"}, {"ddim", "DimStyles"},
            // Riferimenti esterni come AutoCAD: XRIF tavolozza, ALLEGA file.
            {"xrif", "@xrefpalette"}, {"_xref", "@xrefpalette"}, {"xref", "@xrefpalette"},
            {"xr", "@xrefpalette"}, {"rifest", "@xrefpalette"}, {"allega", "@xrefattach"},
            {"_attach", "@xrefattach"}, {"xallega", "@xrefattach"}, {"_xattach", "@xrefattach"},
            {"xa", "@xrefattach"}};
        // Spazio modello mobile: SPAZIOM entra nella finestra, SPAZIOC torna al foglio.
        static const QStringList enter{"spaziom", "mspazio", "_mspace", "mspace", "sm", "ms"}, leave{"spazioc", "pspazio", "_pspace", "pspace", "ps"};
        if (enter.contains(c) || leave.contains(c)) {
            auto* view = dynamic_cast<QG_GraphicView*>(m_view);
            const RS_Graphic* graphic = view != nullptr ? view->getGraphic() : nullptr;
            if (graphic != nullptr && graphic->displayedLayoutHandle() != 0) {
                view->activatePaperViewport(enter.contains(c), RS_Vector(false));
                return true;
            }
        }
        if (const auto it = fileCommands.constFind(c); it != fileCommands.constEnd()) {
            if (QC_ApplicationWindow* app = QC_ApplicationWindow::getAppWindow().get()) {
                if (it.value().startsWith(QLatin1Char('@'))) {
                    const bool attach = it.value() == QStringLiteral("@xrefattach");
                    QMetaObject::invokeMethod(app, [app, attach]() { app->showXrefPalette(attach); },
                                              Qt::QueuedConnection);
                    return true;
                }
                if (QAction* action = app->getAction(it.value())) {
                    QMetaObject::invokeMethod(action, &QAction::trigger, Qt::QueuedConnection);
                    return true;
                }
            }
        }
        RS_DEBUG->print("QG_ActionHandler::command: convert cmd to action type");
        // command for new action:
        const RS2::ActionType type = RS_COMMANDS->cmdToAction(cmd);
        if (type != RS2::ActionNone) {
            if (type == lc_acad::ActionDrawPaperViewport) {
                // Le finestre si creano sul foglio, anche partendo da dentro una finestra.
                if (auto* view = dynamic_cast<QG_GraphicView*>(m_view)) view->leaveFloatingViewport();
            }
            RS_DEBUG->print("QG_ActionHandler::command: setting current action");
            //special handling, currently needed for snap actions
            if (!m_snapManager->tryToProcessSnapActions(type)) {
                //not handled yet
                bool startInLineMode = type == RS2::ActionDrawPolyline;
                setCurrentAction(type, startInLineMode ? &startInLineMode : nullptr);
                m_lastCommandAction = type;
            }
            RS_DEBUG->print("QG_ActionHandler::command: current action set");
            return true;
        }
    }
    else {
        return true;
    }

    RS_DEBUG->print("QG_ActionHandler::command: current action not set");
    return false;
}

void QG_ActionHandler::setSnaps(const RS_SnapMode& s) const {
    m_snapManager->setSnaps(s);
}

// void QG_ActionHandler::slotSnapIntersectionManual() {
//disableSnaps();
/*if (snapIntersectionManual) {
    snapIntersectionManual->setChecked(true);
}*/
/*if (snapToolBar) {
    snapToolBar->setSnapMode(RS2::SnapIntersectionManual);
}*/
//setCurrentAction(RS2::ActionSnapIntersectionManual);
// }

// fixme - sand - files - rework snap middle value, it's not consistent with other actions !!!!
void QG_ActionHandler::slotSnapMiddleManual() const {
    setCurrentAction(RS2::ActionSnapMiddleManual);
}

void QG_ActionHandler::slotSetRelativeZero() const {
    setCurrentAction(RS2::ActionSetRelativeZero);
}

void QG_ActionHandler::slotLockRelativeZero(const bool on) const {
    m_snapManager->setRelativeZeroLock(on);
    // calling view directly instead of action to ensure that button for action will not be unchecked after action init/finish
    m_view->getViewPort()->lockRelativeZero(on);
}

void QG_ActionHandler::setDocumentAndView(RS_Document* doc, RS_GraphicView* graphicView) {
    m_actionContext->setDocumentAndView(doc, graphicView);
    if (m_snapManager != nullptr) {
        m_snapManager->setGraphicView(graphicView);
    }
    m_view = graphicView;
    m_document = doc;
}

QString QG_ActionHandler::lastCommandName() const {
    if (m_lastCommandAction == RS2::ActionNone) {
        return {};
    }
    for (const auto& group : lc_acad::g_acadAliases) {
        if (group.action == m_lastCommandAction && group.names.size() > 0) {
            return QString::fromUtf8(*group.names.begin()).toUpper();
        }
    }
    return RS_COMMANDS->getCommandForAction(m_lastCommandAction).toUpper();
}
