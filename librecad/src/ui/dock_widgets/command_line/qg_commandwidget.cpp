/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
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

#include "qg_commandwidget.h"

#include <QDockWidget>
#include <QFileDialog>
#include <QKeyEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QApplication>
#include <QCursor>
#include <QLabel>
#include <QTimer>

#include "lc_coordinates_parser.h"
#include "qc_applicationwindow.h"
#include "qg_actionhandler.h"
#include "rs_commands.h"
#include "lc_acadaliases.h"
#include "rs_settings.h"
/*
 *  Constructs a QG_CommandWidget as a child of 'parent', with the
 *  name 'name' and widget flags set to 'f'.
 */
namespace {
// ALCOCAD: completamento automatico come AutoCAD ("lin" + Invio = LINEA).
QString acadAutoComplete(const QString& typed) {
    if (typed.size() < 2) {
        return {};
    }
    for (const QChar ch : typed) {
        if (!ch.isLetter() && ch != QLatin1Char('_')) return {};
    }
    static const char* const extra[] = {"salva", "salvacome", "apri", "nuovo", "chiudi", "stampa", "xrif", "allega"};
    QString best;
    const auto consider = [&](const QString& name) {
        if (name.size() > typed.size() && name.startsWith(typed, Qt::CaseInsensitive) &&
            (best.isEmpty() || name.size() < best.size())) {
            best = name;
        }
    };
    for (const auto& group : lc_acad::g_acadAliases) {
        if (group.names.size() > 0) consider(QString::fromLatin1(*group.names.begin()));
    }
    for (const char* name : extra) consider(QString::fromLatin1(name));
    if (best.isEmpty()) {
        for (const auto& group : lc_acad::g_acadAliases) {
            for (const char* name : group.names) consider(QString::fromLatin1(name));
        }
    }
    return best;
}

}

QG_CommandWidget::QG_CommandWidget(QG_ActionHandler* actionHandler, QWidget* parent, const char* name, const Qt::WindowFlags fl)
    : LC_GraphicViewAwareWidget(parent, name, fl)
      , m_actionHandler(actionHandler) {
    setObjectName(name);
    setupUi(this);

    // ALCOCAD: barra di comando come AutoCAD, con richiesta del comando e
    // testo digitato sulla stessa riga e "Digitare un comando" a riposo.
    gridLayout->removeWidget(lCommand);
    gridLayout->removeWidget(leCommand);
    gridLayout->removeWidget(options_button);
    auto* bar = new QFrame(this);
    bar->setObjectName(QStringLiteral("AcadCommandBar"));
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(2, 0, 2, 0);
    // ALCOCAD: stile scritto qui (non solo nel .qss) perché la riga resti
    // leggibile anche se il foglio di stile non viene caricato.
    bar->setStyleSheet(QStringLiteral(
        "QFrame#AcadCommandBar { background-color: #c8cacd; border: 1px solid #5a6474; min-height: 28px; }"
        "QFrame#AcadCommandBar QLabel { background: transparent; color: #0b3f73; font-size: 10pt; }"
        "QFrame#AcadCommandBar QLineEdit { background: transparent; border: none; color: #000000;"
        " font-size: 10pt; min-height: 26px; selection-background-color: #2a6fb0; }"
        "QFrame#AcadCommandBar QToolButton { background: transparent; border: none; }"));
    row->setSpacing(4);
    lCommand->setWordWrap(false);
    lCommand->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    lCommand->setText(QString());
    lCommand->hide();
    leCommand->setPlaceholderText(tr("Digitare un comando"));
    {
        QPalette pal = leCommand->palette();
        pal.setColor(QPalette::PlaceholderText, QColor(0x55, 0x5a, 0x62));
        pal.setColor(QPalette::Text, QColor(0x11, 0x11, 0x11));
        leCommand->setPalette(pal);
    }
    row->addWidget(options_button);
    row->addWidget(lCommand);
    row->addWidget(leCommand, 1);
    gridLayout->addWidget(bar, 2, 0, 1, 2);
    connect(leCommand, &QG_CommandEdit::command, this, &QG_CommandWidget::handleCommand);
    connect(leCommand, &QG_CommandEdit::escape, this, &QG_CommandWidget::escape);
    connect(leCommand, &QG_CommandEdit::focusOut, this, &QG_CommandWidget::setNormalMode);
    connect(leCommand, &QG_CommandEdit::focusIn, this, &QG_CommandWidget::setCommandMode);
    connect(leCommand, &QG_CommandEdit::spacePressed, this, &QG_CommandWidget::spacePressed);
    connect(leCommand, &QG_CommandEdit::tabPressed, this, &QG_CommandWidget::tabPressed);
    connect(leCommand, &QG_CommandEdit::clearCommandsHistory, teHistory, &QG_CommandHistory::clear);
    connect(leCommand, &QG_CommandEdit::message, this, &QG_CommandWidget::appendHistory);
    connect(leCommand, &QG_CommandEdit::keycode, this, &QG_CommandWidget::handleKeycode);

    m_keycodeAction = new QAction(QObject::tr("Keycode mode"), this);
    m_keycodeAction->setObjectName("keycode_action");
    m_keycodeAction->setCheckable(true);
    connect(m_keycodeAction, &QAction::toggled, this, &QG_CommandWidget::setKeycodeMode);
    options_button->addAction(m_keycodeAction);
    m_keycodeAction->setChecked(LC_GET_ONE_BOOL("Widgets", "KeycodeMode", false));

    const auto a2 = new QAction(QObject::tr("Load command file"), this);
    connect(a2, &QAction::triggered, this, &QG_CommandWidget::chooseCommandFile);
    options_button->addAction(a2);

    const auto a3 = new QAction(QObject::tr("Paste multiple commands"), this);
    connect(a3, &QAction::triggered, leCommand, &QG_CommandEdit::modifiedPaste);
    options_button->addAction(a3);

    options_button->setStyleSheet("QToolButton::menu-indicator { image: none; }");

    // For convenience of re-docking a floating command widget. Without this button,
    // the title bar may not have a "dock" button.
    // The m_docking button allows user to re-dock the command widget
    m_docking = new QAction(tr("Dock"), this);
    addAction(m_docking);
    connect(m_docking, &QAction::triggered, this, &QG_CommandWidget::dockingButtonTriggered);

    options_button->addAction(m_docking);

    // ALCOCAD: input dinamico come in AutoCAD, vicino al cursore compaiono il
    // messaggio del comando e quello che si sta scrivendo.
    m_dynInput = new QLabel(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    m_dynInput->setAttribute(Qt::WA_ShowWithoutActivating);
    m_dynInput->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dynInput->setStyleSheet(QStringLiteral(
        "QLabel { background-color: #f4f5f7; color: #000000; border: 1px solid #6b7686;"
        " padding: 2px 6px; font-size: 9pt; }"));
    m_dynTimer = new QTimer(this);
    m_dynTimer->setInterval(40);
    connect(m_dynTimer, &QTimer::timeout, this, &QG_CommandWidget::updateDynamicInput);
    m_dynTimer->start();
    connect(leCommand, &QLineEdit::textChanged, this, &QG_CommandWidget::updateDynamicInput);
}

void QG_CommandWidget::updateDynamicInput() {
    if (m_dynInput == nullptr) {
        return;
    }
    const QPoint cursor = QCursor::pos();
    QWidget* under = QApplication::widgetAt(cursor);
    bool overView = false;
    for (QWidget* w = under; w != nullptr; w = w->parentWidget()) {
        if (w->inherits("QG_GraphicView")) { overView = true; break; }
    }
    const QString typed = leCommand->text();
    QString prompt = lCommand->isVisible() ? lCommand->text() : QString();
    QString text;
    if (!prompt.isEmpty() && !typed.isEmpty()) {
        text = prompt + QStringLiteral("  ") + typed;
    } else if (!typed.isEmpty()) {
        const QString completed = acadAutoComplete(typed);
        text = completed.isEmpty() ? typed : typed + QStringLiteral("   \u2192 ") + completed.toUpper();
    } else {
        text = prompt;
    }
    const bool show = LC_GET_ONE_BOOL("Widgets", "DynamicInput", true) && overView && !text.isEmpty() && QApplication::activeWindow() != nullptr
                      && QApplication::activePopupWidget() == nullptr;
    if (!show) {
        if (m_dynInput->isVisible()) m_dynInput->hide();
        return;
    }
    if (m_dynInput->text() != text) {
        m_dynInput->setText(text);
        m_dynInput->adjustSize();
    }
    m_dynInput->move(cursor + QPoint(20, 20));
    if (!m_dynInput->isVisible()) m_dynInput->show();
}

/*
 *  Destroys the object and frees any allocated resources
 */
QG_CommandWidget::~QG_CommandWidget() {
    LC_SET_ONE("Widgets", "KeycodeMode", m_keycodeAction->isChecked());
    delete m_dynInput;
}

/*
 *  Sets the strings of the subwidgets using the current
 *  language.
 */
void QG_CommandWidget::languageChange() {
    retranslateUi(this);
}

bool QG_CommandWidget::eventFilter(QObject*/*obj*/, QEvent* event) {
    if (event != nullptr && event->type() == QEvent::KeyPress) {
        const auto e = static_cast<QKeyEvent*>(event);

        const int key{e->key()};
        switch (key) {
            case Qt::Key_Return:
            case Qt::Key_Enter: {
                // ALCOCAD: Invio a vuoto passa dalla riga di comando, che come in
                // AutoCAD ripete l'ultimo comando o chiude quello in corso.
                break;
            }
            case Qt::Key_Escape:
                return false;
            case Qt::Key_Space:
                if (!hasFocus() && LC_GET_BOOL("Keyboard/ToggleFreeSnapOnSpace", false)) {
                    // do not take focus here
                    spacePressed();
                    e->accept();
                    return true;
                }
                break;
            default:
                break;
        }

        //detect Ctl- Alt- modifier, but not Shift
        //This should avoid filtering shortcuts, such as Ctl-C
        const Qt::KeyboardModifiers modifiers{e->modifiers()};
        if (!(Qt::GroupSwitchModifier == modifiers && Qt::Key_At == key) // let '@' key pass for relative coords
            && modifiers != Qt::KeypadModifier && modifiers & (Qt::KeyboardModifierMask ^ Qt::ShiftModifier) & (Qt::KeyboardModifierMask ^ Qt::ControlModifier)) {
            return false;
        }
        const bool isGraphicViewEvent = (key != Qt::Key_Shift) &&
            (key != Qt::Key_Control) &&
            (key != Qt::Key_Up) &&
            (key != Qt::Key_Left) &&
            (key != Qt::Key_Right) &&
            (key != Qt::Key_Down) &&
            (key != Qt::Key_Plus) &&
            (key != Qt::Key_Minus) &&
            (key != Qt::Key_Tab);
        // prevent focus for graphic-view specific keys
        if (isGraphicViewEvent) {
            focusWidget();
            QApplication::postEvent(leCommand, e->clone());
            e->accept();
            return true;
        }
        const auto eventClone = e->clone();
        QApplication::postEvent(QC_ApplicationWindow::getAppWindow().get(), eventClone);
        if (!eventClone->isAccepted()) {
            QApplication::postEvent(leCommand, e->clone());
        }
        e->accept();
        return true;
    }

    return false;
}

void QG_CommandWidget::focusWidget() {
    if (!isActiveWindow()) {
        activateWindow();
    }

    const auto newEvent = new QFocusEvent(QEvent::FocusIn);
    QApplication::postEvent(leCommand, newEvent);
    leCommand->setFocus();
}

void QG_CommandWidget::setCommand(const QString& cmd) const {
    if (cmd.isEmpty()) {
        lCommand->setText(QString());
        lCommand->hide();
        leCommand->setPlaceholderText(tr("Digitare un comando"));
        return;
    }
    lCommand->show();
    leCommand->setPlaceholderText(QString());
    {
        if (!cmd.endsWith(":")) {
            lCommand->setText(cmd + ":");
        }
        else {
            lCommand->setText(cmd);
        }
    }
}

void QG_CommandWidget::setInput(const QString& cmd) const {
    leCommand->setText(cmd);
    leCommand->setFocus();
}

void QG_CommandWidget::appendHistory(const QString& msg) const {
    teHistory->append(msg);
}

namespace {
bool isKeycodeToggle(const QString& cmd) {
    // A user-defined alias must still reach the normal action handler.
    return (cmd.compare("keycode", Qt::CaseInsensitive) == 0 || cmd.compare("kc", Qt::CaseInsensitive) == 0)
        && RS_COMMANDS->cmdToAction(cmd, false) == RS2::ActionNone;
}
}

void QG_CommandWidget::handleCommand(QString cmd) const {
    cmd = cmd.simplified();
    bool isAction = false;
    if (!cmd.isEmpty()) {
        appendHistory(cmd);
    }

    if (isKeycodeToggle(cmd)) {
        m_keycodeAction->toggle();
        isAction = true;
    }
    else if (m_actionHandler != nullptr) {
        isAction = m_actionHandler->command(cmd);
        if (!isAction && !LC_CoordinatesParser::isCoordinate(cmd)) {
            const QString completed = acadAutoComplete(cmd);
            if (!completed.isEmpty()) {
                appendHistory(tr("Comando: %1").arg(completed.toUpper()));
                isAction = m_actionHandler->command(completed);
            }
        }
    }

    // a coordinate is no command, even without an action to take it
    if (!isAction && !cmd.isEmpty() && !LC_CoordinatesParser::isCoordinate(cmd)) {
        appendHistory(tr("Unknown command: %1").arg(cmd));
    }

    leCommand->setText("");
}

void QG_CommandWidget::spacePressed() const {
    if (m_actionHandler != nullptr) {
        m_actionHandler->command({});
    }
}

// fixme - review ouptput to command widget
//fixme - add generic help command (as TAB for empy)

void QG_CommandWidget::tabPressed() const {
    if (m_actionHandler != nullptr) {
        QString typed = leCommand->text();

        // check current command:
        QStringList choices = m_actionHandler->getAvailableCommands();
        if (choices.empty()) {
            choices = RS_COMMANDS->complete(typed);
        }

        QStringList reducedChoices;
        std::copy_if(choices.cbegin(), choices.cend(), std::back_inserter(reducedChoices),
                     [&typed](const QString& cmd) {
                         return typed.isEmpty() || cmd.startsWith(typed, Qt::CaseInsensitive);
                     });

        // command found:
        if (reducedChoices.count() == 1) {
            leCommand->setText(reducedChoices.first());
        }
        else if (!reducedChoices.isEmpty()) {
            const QString proposal = getRootCommand(reducedChoices, typed);
            appendHistory(reducedChoices.join(", "));
            const QString aliasFile = RS_Commands::getAliasFile();
            if (!aliasFile.isEmpty()) {
                appendHistory(tr("Command Alias File: %1").arg(aliasFile));
            }
            leCommand->setText(proposal);
        }
    }
}

void QG_CommandWidget::escape() const {
    //leCommand->clearFocus();
    if (m_actionHandler != nullptr) {
        m_actionHandler->command(RS_Commands::localizedCommand("escape", "escape, go back from action steps",
                                                                "QG_ActionHandler"));
    }
}

void QG_CommandWidget::setActionHandler(QG_ActionHandler* ah) {
    m_actionHandler = ah;
}

void QG_CommandWidget::setCommandMode() const {
    QPalette palette;
    palette.setColor(lCommand->foregroundRole(), QColor(0x0b, 0x3f, 0x73));
    lCommand->setPalette(palette);
}

void QG_CommandWidget::setNormalMode() const {
    QPalette palette;
    palette.setColor(lCommand->foregroundRole(), QColor(0x2b, 0x2b, 0x2b));
    lCommand->setPalette(palette);
}

QString QG_CommandWidget::getRootCommand(const QStringList& cmdList, const QString& typed) {
    //do we have to check for empty cmdList?
    if (cmdList.empty()) {
        return QString();
    }

    //find the shortest string in cmdList
    const auto& shortestString = *std::min_element(cmdList.begin(), cmdList.end(),
                                                   [](const QString& a, const QString& b) -> bool {
                                                       return a.size() < b.size();
                                                   }
        );
    const int lengthShortestString = shortestString.size();

    // Now we parse the cmdList list, character of each item by character.
    int low = typed.length();
    int high = lengthShortestString + 1;

    while (high > low + 1) {
        const int mid = (high + low) / 2;
        bool common = true;

        const QString& proposal = shortestString.left(mid);
        for (const auto& substring : cmdList) {
            if (!substring.startsWith(proposal)) {
                common = false;
                break;
            }
        }
        if (common) {
            low = mid;
        }
        else {
            high = mid;
        }
    }

    // As we assign just before mid value to low (if strings are common), we can use it as parameter for left.
    // If not common -> low value does not changes, even if escaping from the while. This avoids weird behaviors like continuing completion when pressing tab.
    return shortestString.left(low);
}

void QG_CommandWidget::chooseCommandFile() {
    const QString path = QFileDialog::getOpenFileName(this);
    if (!path.isEmpty()) {
        leCommand->readCommandFile(path);
    }
}

void QG_CommandWidget::handleKeycode(const QString& code) const {
    if (isKeycodeToggle(code)) {
        appendHistory(code);
        m_keycodeAction->toggle();
        leCommand->clear();
    }
    else if (m_actionHandler && m_actionHandler->keycode(code)) {
        leCommand->clear();
    }
}

void QG_CommandWidget::setKeycodeMode(const bool state) const {
    leCommand->setKeyCodeMode(state);
}

void QG_CommandWidget::dockingButtonTriggered(bool /*docked*/) {
    auto* cmdDockWidget = QC_ApplicationWindow::getAppWindow()->findChild<QDockWidget*>("command_dockwidget");
    cmdDockWidget->setFloating(!cmdDockWidget->isFloating());
    m_docking->setText(cmdDockWidget->isFloating() ? tr("Dock") : tr("Float"));
    setWindowTitle(cmdDockWidget->isFloating() ? tr("Command Line") : tr("Cmd"));
}
