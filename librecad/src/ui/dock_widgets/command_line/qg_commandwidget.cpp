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

#include <QDateTime>
#include <QMainWindow>
#include <QStyle>
#include <QTextCursor>
#include <QVBoxLayout>

#include "lc_acadicons.h"
#include "qc_mdiwindow.h"
#include "qg_graphicview.h"
#include "rs_actioninterface.h"

#include <QDockWidget>
#include <QFileDialog>
#include <QKeyEvent>
#include <memory>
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
    static const char* const extra[] = {"salva", "salvacome", "apri", "nuovo", "chiudi", "stampa", "xrif", "allega", "dimstile", "anteprima", "esportapdf"};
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
    m_bar = bar;
    bar->setProperty("acadActive", false);
    bar->setStyleSheet(QStringLiteral(
        "QFrame#AcadCommandBar { background-color: #b9bdbd; border: 1px solid #5a6474; min-height: 24px; }"
        "QFrame#AcadCommandBar[acadActive=\"true\"] { background-color: #ffffff; }"
        "QFrame#AcadCommandBar QLabel { background: transparent; color: #000000; font-family: Consolas, 'DejaVu Sans Mono', monospace; font-size: 9pt; }"
        "QFrame#AcadCommandBar QLineEdit { background: transparent; border: none; color: #000000;"
        " font-family: Consolas, 'DejaVu Sans Mono', monospace; font-size: 9pt; min-height: 22px;"
        " padding: 0; selection-background-color: #2a6fb0; }"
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
    m_promptIcon = new QLabel(bar);
    m_promptIcon->setFixedWidth(20);
    m_promptIcon->setText(QStringLiteral("<b style='color:#3b4453'>&gt;_</b>"));
    lCommand->setTextFormat(Qt::RichText);
    // Le opzioni tra parentesi quadre si possono cliccare, come in AutoCAD.
    connect(lCommand, &QLabel::linkActivated, this, &QG_CommandWidget::handleCommand);
    row->addWidget(options_button);
    row->addWidget(m_promptIcon);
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
    m_dynInput = new QWidget(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    m_dynInput->setAttribute(Qt::WA_ShowWithoutActivating);
    m_dynInput->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dynInput->setAttribute(Qt::WA_TranslucentBackground);
    {
        auto* line = new QHBoxLayout(m_dynInput);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(3);
        line->setSizeConstraint(QLayout::SetFixedSize);
        m_dynPrompt = new QLabel(m_dynInput);
        m_dynPrompt->setTextFormat(Qt::PlainText);
        m_dynPrompt->setStyleSheet(QStringLiteral(
            "QLabel { background-color: #92969a; color: #000000; border: 1px solid #000000; padding: 1px 4px; font-size: 9pt; }"));
        m_dynTyped = new QLabel(m_dynInput);
        m_dynTyped->setTextFormat(Qt::PlainText);
        m_dynTyped->setStyleSheet(QStringLiteral(
            "QLabel { background-color: #ffffff; color: #000000; border: 1px solid #000000; padding: 1px 4px; font-size: 9pt; }"));
        line->addWidget(m_dynPrompt);
        line->addWidget(m_dynTyped);
    }
    m_dynTimer = new QTimer(this);
    m_dynTimer->setInterval(40);
    connect(m_dynTimer, &QTimer::timeout, this, &QG_CommandWidget::updateDynamicInput);
    connect(m_dynTimer, &QTimer::timeout, this, &QG_CommandWidget::placeOverlay);
    m_dynTimer->start();
    if (LC_GET_ONE_BOOL("Widgets", "AlcoCommandOverlay", true)) {
        QTimer::singleShot(0, this, &QG_CommandWidget::setupOverlay);
    }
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
    // La richiesta senza le opzioni: AutoCAD le mostra solo nella riga di comando.
    QString prompt = m_prompt;
    const int bracket = prompt.indexOf('[');
    if (bracket > 0) prompt = prompt.left(bracket).trimmed();
    if (prompt.endsWith(':')) prompt.chop(1);
    QString shown = typed;
    if (m_prompt.isEmpty() && !typed.isEmpty()) {
        const QString completed = acadAutoComplete(typed);
        shown = completed.isEmpty() ? typed.toUpper() : typed.toUpper() + QStringLiteral("   \u2192 ") + completed.toUpper();
    }
    const bool show = LC_GET_ONE_BOOL("Widgets", "DynamicInput", true) && overView &&
                      !(prompt.isEmpty() && shown.isEmpty()) && QApplication::activeWindow() != nullptr
                      && QApplication::activePopupWidget() == nullptr;
    if (!show) {
        if (m_dynInput->isVisible()) m_dynInput->hide();
        return;
    }
    if (m_dynPrompt->text() != prompt) m_dynPrompt->setText(prompt);
    if (m_dynTyped->text() != shown) m_dynTyped->setText(shown);
    m_dynPrompt->setVisible(!prompt.isEmpty());
    m_dynTyped->setVisible(!shown.isEmpty());
    m_dynInput->move(cursor + QPoint(16, 18));
    if (!m_dynInput->isVisible()) m_dynInput->show();
}

/** Comando in corso: tipo di azione e nome di AutoCAD ("LINEA"). */
int QG_CommandWidget::currentCommand(QString& name) const {
    name.clear();
    if (m_actionHandler == nullptr) return -1;
    const RS_ActionInterface* action = m_actionHandler->getCurrentAction();
    if (action == nullptr) return -1;
    const RS2::ActionType type = action->rtti();
    for (const auto& group : lc_acad::g_acadAliases) {
        if (group.action == type && group.names.size() > 0) {
            name = QString::fromUtf8(*group.names.begin()).toUpper();
            break;
        }
    }
    return static_cast<int>(type);
}

/** Richiesta come in AutoCAD: nome in grassetto, opzioni su fondo grigio con la scorciatoia in blu. */
void QG_CommandWidget::renderPrompt() const {
    const bool active = !m_prompt.isEmpty();
    leCommand->setProperty("acadBusy", active);
    if (m_bar->property("acadActive").toBool() != active) {
        m_bar->setProperty("acadActive", active);
        m_bar->style()->unpolish(m_bar);
        m_bar->style()->polish(m_bar);
    }
    if (!active) {
        lCommand->clear();
        lCommand->hide();
        leCommand->setPlaceholderText(tr("Digitare un comando"));
        return;
    }
    QString html;
    if (!m_promptName.isEmpty()) html = QStringLiteral("<b>%1</b> ").arg(m_promptName);
    const int from = m_prompt.indexOf('[');
    const int to = m_prompt.indexOf(']', from + 1);
    if (from >= 0 && to > from) {
        html += m_prompt.left(from).toHtmlEscaped() + QStringLiteral("[");
        QStringList chips;
        for (const QString& option : m_prompt.mid(from + 1, to - from - 1).split('/')) {
            QString text;
            for (const QChar c : option) {
                text += c.isUpper() ? QStringLiteral("<span style='color:#1414c8'>%1</span>").arg(c)
                                    : QString(c).toHtmlEscaped();
            }
            chips << QStringLiteral("<a href='%1' style='text-decoration:none;color:#000000;background-color:#d2d2d2'>%2</a>")
                         .arg(option.toHtmlEscaped(), text);
        }
        html += chips.join(QStringLiteral(" ")) + m_prompt.mid(to).toHtmlEscaped();
    } else {
        html += m_prompt.toHtmlEscaped();
    }
    lCommand->setText(html);
    // Le richieste lunghe vanno a capo e la riga si alza, come in AutoCAD.
    lCommand->setWordWrap(false);
    lCommand->setMinimumSize(0, 0);
    lCommand->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    const int room = m_bar->width() - 170;
    const int wanted = lCommand->sizeHint().width();
    if (room > 200 && wanted > room) {
        lCommand->setWordWrap(true);
        lCommand->setFixedSize(room, lCommand->heightForWidth(room));
    } else {
        lCommand->setFixedWidth(wanted);
    }
    lCommand->show();
    leCommand->setPlaceholderText(QString());
}

/** Toglie la riga di comando dalla tavolozza e la mette sul disegno, in basso al centro. */
void QG_CommandWidget::setupOverlay() {
    QMainWindow* mainWindow = QC_ApplicationWindow::getAppWindow().get();
    if (mainWindow == nullptr || m_overlay != nullptr) return;
    m_overlay = new QWidget(mainWindow);
    m_overlay->setObjectName(QStringLiteral("AcadCommandOverlay"));
    m_overlay->setStyleSheet(QStringLiteral("QWidget#AcadCommandOverlay { background: transparent; }"));
    auto* column = new QVBoxLayout(m_overlay);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(1);
    column->addStretch(1);
    m_recentView = new QLabel(m_overlay);
    m_recentView->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_recentView->setTextFormat(Qt::RichText);
    m_recentView->setStyleSheet(QStringLiteral(
        "QLabel { background: transparent; font-family: Consolas, 'DejaVu Sans Mono', monospace; font-size: 9pt; }"));
    column->addWidget(m_recentView);
    teHistory->setParent(m_overlay);
    teHistory->setFixedHeight(270);
    teHistory->setStyleSheet(QStringLiteral(
        "QTextEdit { background-color: #c7c9c8; color: #000000; border: 1px solid #5a6474;"
        " font-family: Consolas, 'DejaVu Sans Mono', monospace; font-size: 9pt;"
        " selection-color: white; selection-background-color: #2a6cb0; }"));
    column->addWidget(teHistory);
    teHistory->hide();
    column->addWidget(m_bar);
    m_overlay->hide();
    if (auto* dock = mainWindow->findChild<QDockWidget*>(QStringLiteral("command_dockwidget"))) dock->hide();
    placeOverlay();
}

void QG_CommandWidget::toggleHistory() {
    if (m_overlay == nullptr) return;
    teHistory->setVisible(teHistory->isHidden());
    if (!teHistory->isHidden()) {
        teHistory->moveCursor(QTextCursor::End);
        teHistory->ensureCursorVisible();
    }
    placeOverlay();
}

void QG_CommandWidget::placeOverlay() {
    // Il nome del comando si conosce solo a comando avviato: si aggiorna qui.
    QString name;
    currentCommand(name);
    if (!m_prompt.isEmpty() && name != m_promptName) {
        m_promptName = name;
        renderPrompt();
    }
    if (m_overlay == nullptr) return;
    auto& app = QC_ApplicationWindow::getAppWindow();
    QC_MDIWindow* window = app->getCurrentMDIWindow();
    QWidget* view = window != nullptr ? window->getGraphicView() : nullptr;
    if (view == nullptr || !view->isVisible()) {
        if (!m_overlay->isHidden()) m_overlay->hide();
        return;
    }
    // Le ultime tre righe compaiono sopra la riga di comando e poi svaniscono.
    const bool fresh = QDateTime::currentMSecsSinceEpoch() - m_recentTime < 7000;
    QString html;
    if (teHistory->isHidden() && (fresh || !m_prompt.isEmpty())) {
        for (const QString& line : m_recent) {
            html += QStringLiteral("<div><span style='background-color:#5b6066;color:#f0f0f0'>&nbsp;%1&nbsp;</span></div>")
                        .arg(line.toHtmlEscaped());
        }
    }
    if (m_recentView->text() != html) {
        m_recentView->setText(html);
        m_recentView->setVisible(!html.isEmpty());
    }
    const QRect area(view->mapTo(app.get(), QPoint(0, 0)), view->size());
    const int w = qMin(area.width() - 40, qMax(460, area.width() * 7 / 10));
    const int h = m_overlay->sizeHint().height();
    const QRect place(area.x() + (area.width() - w) / 2 + 10, area.bottom() - h - 8, w, h);
    if (m_overlay->geometry() != place) m_overlay->setGeometry(place);
    if (m_overlay->isHidden()) {
        m_overlay->show();
        m_overlay->raise();
    }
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
            // ALCOCAD: subito, non in coda: la lettera dopo arriva gia' alla riga di
            // comando e passerebbe davanti alla prima ("RIXF" invece di "XRIF").
            const std::unique_ptr<QEvent> first(e->clone());
            QApplication::sendEvent(leCommand, first.get());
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
    QString prompt = cmd.trimmed();
    if (!prompt.isEmpty() && !prompt.endsWith(':')) prompt += ':';
    if (prompt == m_prompt) {
        return;
    }
    // Come in AutoCAD, ogni richiesta soddisfatta resta nella cronologia.
    // Quella comparsa un attimo prima della fine del comando invece non e' mai stata posta.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_prompt.isEmpty() && !m_promptLogged && !(prompt.isEmpty() && now - m_promptTime < 60)) {
        appendHistory(m_prompt);
    }
    m_promptTime = now;
    m_promptLogged = false;
    m_prompt = prompt;
    currentCommand(m_promptName);
    renderPrompt();
}

void QG_CommandWidget::setInput(const QString& cmd) const {
    leCommand->setText(cmd);
    leCommand->setFocus();
}

void QG_CommandWidget::appendHistory(const QString& msg) const {
    teHistory->append(msg);
    m_recent << msg;
    while (m_recent.size() > 3) m_recent.removeFirst();
    m_recentTime = QDateTime::currentMSecsSinceEpoch();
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
    if (!m_prompt.isEmpty()) {
        appendHistory(cmd.isEmpty() ? m_prompt : m_prompt + ' ' + cmd);
        m_promptLogged = true;
    } else if (!cmd.isEmpty()) {
        appendHistory(tr("Comando: %1").arg(cmd.toUpper()));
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
    if (m_overlay != nullptr) {
        // Esc annulla tutto il comando, come in AutoCAD.
        if (!m_prompt.isEmpty()) {
            appendHistory(m_prompt + tr(" *Annulla*"));
            m_promptLogged = true;
        } else {
            appendHistory(tr("Comando: *Annullato*"));
        }
        if (QC_ApplicationWindow* app = QC_ApplicationWindow::getAppWindow().get()) {
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(app, &esc);
        }
        return;
    }
    if (m_actionHandler != nullptr) {
        m_actionHandler->command(RS_Commands::localizedCommand("escape", "escape, go back from action steps",
                                                                "QG_ActionHandler"));
    }
}

void QG_CommandWidget::setActionHandler(QG_ActionHandler* ah) {
    m_actionHandler = ah;
}

void QG_CommandWidget::setCommandMode() const {
}

void QG_CommandWidget::setNormalMode() const {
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
