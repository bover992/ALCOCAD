#include <functional>
#include <algorithm>
/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2026 LibreCAD www.librecad.org
** Copyright (C) 2018 A. Stebich (librecad@mail.lordofbikes.de)
** Copyright (C) 2018 Simon Wells <simonrwells@gmail.com>
** Copyright (C) 2020 Nikita Letov <letovnn@gmail.com>
** Copyright (C) 2015-2016 ravas (github.com/r-a-v-a-s)
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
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
#include <clocale>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <cstdlib>
#include <cstring>

#include <QApplication>
#include <QByteArray>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSplashScreen>
#include <QTimer>
#include <QDockWidget>
#include <QDebug>
#include <QToolBar>
#include <clocale>

#include "console_command_utils.h"
#include "console_dxf2dwg.h"
#include "console_dxf2pdf.h"
#include "console_dxf2png.h"
#include "lc_application.h"
#include "lc_crash_handler.h"
#include "main.h"
#include <QStyleHints>
#include <QPalette>
#include <QStyleFactory>

#include "lc_iconcolorsoptions.h"
#include "lc_releasechecker.h"
#include "qc_applicationwindow.h"
#include "qg_dlginitial.h"
#include "rs_debug.h"
#include "rs_fontlist.h"
#include "rs_patternlist.h"
#include "rs_settings.h"
#include "rs_system.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#endif

// default version: if not supplied by during building
#ifndef LC_VERSION
#define LC_VERSION "2.2.2-alpha"
#endif

// The application directory name is stringified, so a quoted value (#3003)
// would put the quotes into every resource path.
static_assert(XSTR(QC_APPDIR)[0] != '"', "define QC_APPDIR without quotes");

// fixme - sand - files - complete refactoring
namespace
{
// To a plain text string to the compiled binary
const std::string g_lcVersion{"LC_VISION=" XSTR(LC_VERSION)};

// update splash for alpha/beta names)
    void updateSplash(const std::unique_ptr<QSplashScreen>& splash);

#ifdef Q_OS_WIN
/**
 * On Windows LibreCAD is a GUI program with no console of its own. A converter
 * (librecad dxf2pdf ...) or --help started from a terminal writes its messages
 * to that terminal; output redirected to a file or a pipe stays where it was
 * sent. Call it before the first Qt message.
 */
void attachToParentConsole() {
    // Without a console window Qt logs to OutputDebugString, even when stderr
    // is a file or a pipe, unless told otherwise before its first message.
    const HANDLE errorHandle = GetStdHandle(STD_ERROR_HANDLE);
    if (errorHandle != nullptr && errorHandle != INVALID_HANDLE_VALUE) {
        const DWORD errorType = GetFileType(errorHandle);
        if (errorType == FILE_TYPE_DISK || errorType == FILE_TYPE_PIPE) {
            qputenv("QT_FORCE_STDERR_LOGGING", "1");
        }
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return; // started from Explorer, or a console build that has its own
    }
    FILE* reopened = nullptr;
    if (_fileno(stdout) < 0) {
        freopen_s(&reopened, "CONOUT$", "w", stdout);
    }
    if (_fileno(stderr) < 0) {
        freopen_s(&reopened, "CONOUT$", "w", stderr);
    }
}

/**
 * Whether main() will print --help or the list of debug levels (--debug?)
 * and exit. It reads the arguments exactly as main() does, which only parses
 * them after the application, and its first messages, exist.
 */
bool printsHelpText(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        QString argument = QString::fromLocal8Bit(argv[i]);
        if (argument.compare("-h", Qt::CaseInsensitive) == 0
            || argument.compare("--help", Qt::CaseInsensitive) == 0) {
            return true;
        }
        if (argument.startsWith("-d", Qt::CaseInsensitive) || argument.startsWith("--debug", Qt::CaseInsensitive)) {
            argument.remove(QRegularExpression("^-d"));
            argument.remove(QRegularExpression("^--debug"));
            if (argument.isEmpty() && i + 1 < argc) {
                argument = QString::fromLocal8Bit(argv[++i]); // the level as its own argument
            }
            if (argument.startsWith('?')) {
                return true;
            }
        }
    }
    return false;
}
#endif
}

// ALCOCAD: nessuna finestra di benvenuto. Impostazioni iniziali come AutoCAD
// italiano: interfaccia italiana, comandi italiani (gli alias inglesi _LINE ecc.
// funzionano comunque), unità in millimetri.
bool showFirstLoadSetupDialog() {
    {
        LC_GROUP_GUARD("Appearance");
        LC_SET("Language", QStringLiteral("it"));
        LC_SET("LanguageCmd", QStringLiteral("it"));
    }
    LC_SET_ONE("Defaults", "Unit", QStringLiteral("Millimeter"));
    LC_SET_ONE("Startup", "CheckForNewVersions", false);
    return true;
}

int showHelpMessage() {
    qDebug()<<"Usage: librecad [command] <options> <input file>";
    qDebug()<<"";
    qDebug()<<"Commands:";
    qDebug()<<"";
    qDebug()<<"  dxf2pdf\tConvert DXF file(s) to PDF. Use -h for help.";
    qDebug()<<"  dwg2pdf\tConvert DWG file(s) to PDF. Use -h for help.";
    qDebug()<<"  dxf2png\tConvert DXF file(s) to PNG. Use -h for help.";
    qDebug()<<"  dwg2png\tConvert DWG file(s) to PNG. Use -h for help.";
    qDebug()<<"  dxf2svg\tConvert DXF file(s) to SVG. Use -h for help.";
    qDebug()<<"  dwg2svg\tConvert DWG file(s) to SVG. Use -h for help.";
    qDebug()<<"  dxf2dwg\tConvert DXF file(s) to DWG. Use -h for help.";
    qDebug()<<"  dwg2dxf\tConvert DWG file(s) to DXF. Use -h for help.";
    qDebug()<<"";
    qDebug()<<"Options:";
    qDebug()<<"";
    qDebug()<<"  -h, --help\tdisplay this message";
    qDebug()<<"  -d, --debug <level>";
    qDebug()<<"  --\t\ttreat all following arguments as drawing names";
    qDebug()<<"";
    RS_DEBUG->print( RS_Debug::D_NOTHING, "possible debug levels:");
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Nothing", RS_Debug::D_NOTHING);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Critical", RS_Debug::D_CRITICAL);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Error", RS_Debug::D_ERROR);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Warning", RS_Debug::D_WARNING);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Notice", RS_Debug::D_NOTICE);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Informational", RS_Debug::D_INFORMATIONAL);
    RS_DEBUG->print( RS_Debug::D_NOTHING, "    %d Debugging", RS_Debug::D_DEBUGGING);
    exit(0);
}

void showDebugSetupHelpMessage() {
    RS_DEBUG->print(RS_Debug::D_NOTHING, "possible debug levels:");
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Nothing", RS_Debug::D_NOTHING);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Critical", RS_Debug::D_CRITICAL);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Error", RS_Debug::D_ERROR);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Warning", RS_Debug::D_WARNING);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Notice", RS_Debug::D_NOTICE);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Informational", RS_Debug::D_INFORMATIONAL);
    RS_DEBUG->print(RS_Debug::D_NOTHING, "    %d Debugging", RS_Debug::D_DEBUGGING);
}

void initFontList() {
    RS_DEBUG->print("main: init fontlist..");
    RS_FONTLIST->init();
    RS_DEBUG->print("main: init fontlist: OK");
}

void initPatternList() {
    RS_DEBUG->print("main: init patternlist..");
    RS_PATTERNLIST->init();
    RS_DEBUG->print("main: init patternlist: OK");
}

void loadTranslations() {
    RS_DEBUG->print("main: loading translation..");

    LC_GROUP("Appearance");
    const QString lang = LC_GET_STR("Language", "it");
    const QString langCmd = LC_GET_STR("LanguageCmd", "it");
    LC_GROUP_END();

    RS_SYSTEM->loadTranslation(lang, langCmd);
    RS_DEBUG->print("main: loading translation: OK");
}

void initSystem(char** argv, LC_Application& app) {
    RS_DEBUG->print("param 0: %s", argv[0]);

    const QFileInfo prgInfo( QFile::decodeName(argv[0]) );
    const QString prgDir(prgInfo.absolutePath());

    RS_SYSTEM->init(app.applicationName(), app.applicationVersion(), XSTR(QC_APPDIR), prgDir);
}

void loadFilesOnStartup(QSplashScreen *splash, const QC_ApplicationWindow& appWin, [[maybe_unused]]LC_Application& app, QStringList fileList) {
    RS_DEBUG->print("main: loading files..");
#ifdef __APPLE__
    // get the file list from LC_Application
    fileList << app.fileList();
#endif

    // reopen files that we open during last close of application
    // we'll reopen them if no explicit files to open are provided in command line

    appWin.openFilesOnStartup(fileList, splash);
    RS_DEBUG->print("main: loading files: OK");
}

void loadIconsStylingOptions() {
    LC_IconColorsOptions iconColorsOptions;
    iconColorsOptions.loadSettings();
    iconColorsOptions.applyOptions();
}

int execApplication(LC_Application& app) {
    RS_DEBUG->print("main: entering Qt event loop");
    QCoreApplication::processEvents();

    const int return_code = app.exec();

    RS_DEBUG->print("main: exited Qt event loop");

    // Destroy the singleton
    QC_ApplicationWindow::getAppWindow().reset();
    return return_code;
}

//
bool setupDebugLevel(const char level) {
    switch(level){
        case '?' : {
            showDebugSetupHelpMessage();
            return false;
        }
        case '0' + RS_Debug::D_NOTHING : {
            RS_DEBUG->setLevel(RS_Debug::D_NOTHING);
            break;
        }
        case '0' + RS_Debug::D_CRITICAL : {
            RS_DEBUG->setLevel(RS_Debug::D_CRITICAL);
            break;
        }
        case '0' + RS_Debug::D_ERROR : {
            RS_DEBUG->setLevel(RS_Debug::D_ERROR);
            break;
        }
        case '0' + RS_Debug::D_WARNING : {
            RS_DEBUG->setLevel(RS_Debug::D_WARNING);
            break;
        }
        case '0' + RS_Debug::D_NOTICE : {
            RS_DEBUG->setLevel(RS_Debug::D_NOTICE);
            break;
        }
        case '0' + RS_Debug::D_INFORMATIONAL : {
            RS_DEBUG->setLevel(RS_Debug::D_INFORMATIONAL);
            break;
        }
        case '0' + RS_Debug::D_DEBUGGING : {
            RS_DEBUG->setLevel(RS_Debug::D_DEBUGGING);
            break;
        }
        default : {
            RS_DEBUG->setLevel(RS_Debug::D_DEBUGGING);
            break;
        }
    }
    return true;
}


#define QUICK_TEST_

/**
 * Main. Creates Application window.
 */
 // fixme - sand - refactor and split to several specialized functions
#ifndef BUILD_TESTS


#ifdef Q_OS_WIN
#include <QSettings>
// ALCOCAD: modello per i nuovi disegni preso da AutoCAD (QNEW, variabile
// QnewTemplate del profilo nel registro), cosi' i nuovi disegni hanno subito
// i layer e gli stili dell'utente. Il file del modello viene solo letto.
static QString alcoAcadQnewTemplate() {
    for (const char* product : {"AutoCAD LT", "AutoCAD"}) {
        QSettings root(QStringLiteral("HKEY_CURRENT_USER\\Software\\Autodesk\\%1").arg(QLatin1String(product)),
                       QSettings::NativeFormat);
        QStringList releases = root.childGroups();
        std::sort(releases.begin(), releases.end(), std::greater<QString>());
        for (const QString& rel : releases) {
            root.beginGroup(rel);
            for (const QString& prod : root.childGroups()) {
                root.beginGroup(prod + QStringLiteral("/Profiles"));
                QStringList profiles = root.childGroups();
                const QString current = root.value(QStringLiteral("Default")).toString();
                if (!current.isEmpty() && profiles.removeAll(current) > 0) {
                    profiles.prepend(current);
                }
                for (const QString& profile : profiles) {
                    const QString t = root.value(profile + QStringLiteral("/General/QnewTemplate")).toString().trimmed();
                    if (!t.isEmpty() && QFileInfo::exists(t)) {
                        root.endGroup();
                        root.endGroup();
                        return QDir::fromNativeSeparators(t);
                    }
                }
                root.endGroup();
            }
            root.endGroup();
        }
    }
    return {};
}
#endif

int main(int argc, char** argv) {

#ifdef QUICK_TEST

#    else

    LC_CrashHandler::install();

    // Create compilater's error: this QT macros may be in .pro file only.
    //QT_REQUIRE_VERSION(argc, argv, "6.4");

    // May be this code must be on begin of main.cpp?
    #if QT_VERSION < QT_VERSION_CHECK(6, 4, 0)
        #error "This programm requires Qt6 ver.6.4.0 or higher."
    #endif

    // Check first two arguments in order to decide if we want to run librecad
    // as console dxf2pdf or dxf2png tools. On Linux we can create a link to
    // librecad executable and  name it dxf2pdf. So, we can run either:
    //
    //     librecad dxf2pdf [options] ...
    //
    // or just:
    //
    //     dxf2pdf [options] ...
    //
    QStringList consoleCommands = LC_Console::converterCommandNames();
    consoleCommands.append(QStringLiteral("dwg-admission-report"));
    consoleCommands.append(QStringLiteral("dwg2dwg"));
    consoleCommands.append(QStringLiteral("dxf2dxf"));
    const LC_Console::CommandContext consoleCommand =
        LC_Console::detectCommand(argc, argv, consoleCommands);
    if (!consoleCommand.commandName.isEmpty()) {
#ifdef Q_OS_WIN
        attachToParentConsole();
#endif
        const QString& command = consoleCommand.commandName;
        if (command == "dxf2pdf")
            return console_dxf2pdf(argc, argv);
        if (command == "dwg2pdf")
            return console_dwg2pdf(argc, argv);
        if (command == "dxf2png")
            return console_dxf2png(argc, argv);
        if (command == "dwg2png")
            return console_dwg2png(argc, argv);
        if (command == "dxf2svg")
            return console_dxf2svg(argc, argv);
        if (command == "dwg2svg")
            return console_dwg2svg(argc, argv);
        if (command == "dxf2dwg")
            return consoleDxf2dwg(argc, argv);
        if (command == "dwg2dxf")
            return consoleDwg2dxf(argc, argv);
        if (command == "dwg2dwg")
            return consoleDwg2dwg(argc, argv);
        if (command == "dxf2dxf")
            return consoleDxf2dxf(argc, argv);
        if (command == "dwg-admission-report")
            return consoleDwgAdmissionReport(argc, argv);
    }

    // QApplication consumes options such as -style=... even after --.
    const QStringList literalFiles = takeLiteralFileArguments(argc, argv);

#ifdef Q_OS_WIN
    if (printsHelpText(argc, argv)) {
        attachToParentConsole();
    }
#endif

    RS_DEBUG->setLevel(RS_Debug::D_WARNING);

    // Per-monitor DPI rounding policy must be set BEFORE QGuiApplication
    // construction. Qt6's default is PassThrough (full fractional scales
    // honoured); on Windows with 125% / 150% scaling that leaks subpixel
    // metrics into widget layouts and can grow a window 1-2 logical pixels
    // larger than the screen edge would otherwise allow. RoundPreferFloor
    // gives stable integer scales and is the conventional Qt6 hardening.
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::RoundPreferFloor);
#endif

#ifdef Q_OS_LINUX
    const QByteArray xcursorPathEnv = qgetenv("XCURSOR_PATH");
    if (xcursorPathEnv.isEmpty()) {
        const QByteArray defaultPaths = "/usr/share/icons:/usr/local/share/icons:/usr/share/pixmaps";
        qputenv("XCURSOR_PATH", defaultPaths);
    }
#endif


    const auto versionStr = XSTR(LC_VERSION);

    LC_Application app(argc, argv);
    // ALCOCAD: tema scuro in stile AutoCAD. Stile Fusion e tavolozza scura prima di
    // creare icone e finestre, così le icone vengono colorate per lo sfondo scuro.
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    {
        QPalette pal;
        const QColor window(0x34, 0x3b, 0x46);
        const QColor base(0x26, 0x2b, 0x33);
        const QColor text(0xe4, 0xe6, 0xea);
        pal.setColor(QPalette::Window, window);
        pal.setColor(QPalette::WindowText, text);
        pal.setColor(QPalette::Base, base);
        pal.setColor(QPalette::AlternateBase, QColor(0x30, 0x37, 0x42));
        pal.setColor(QPalette::ToolTipBase, QColor(0xf3, 0xf3, 0xf3));
        pal.setColor(QPalette::ToolTipText, QColor(0x1e, 0x1e, 0x1e));
        pal.setColor(QPalette::Text, text);
        pal.setColor(QPalette::Button, QColor(0x46, 0x50, 0x5f));
        pal.setColor(QPalette::ButtonText, text);
        pal.setColor(QPalette::BrightText, Qt::white);
        pal.setColor(QPalette::Highlight, QColor(0x2f, 0x6f, 0xa3));
        pal.setColor(QPalette::HighlightedText, Qt::white);
        pal.setColor(QPalette::Link, QColor(0x4b, 0xa3, 0xd9));
        pal.setColor(QPalette::Disabled, QPalette::Text, QColor(0x7c, 0x84, 0x90));
        pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor(0x7c, 0x84, 0x90));
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x7c, 0x84, 0x90));
        QApplication::setPalette(pal);
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
#endif
    QCoreApplication::setOrganizationName("ALCO INGEGNERIA");
    QGuiApplication::setApplicationDisplayName("ALCOCAD");
    // Application name is "LibreCAD-<schemaMajor>" so each major release
    // line gets its own QSettings backing store. RS_Settings::init() picks
    // up the prior-major store on first launch and copies it in.
    QCoreApplication::setApplicationName(
        QStringLiteral("ALCOCAD-%1").arg(RS_Settings::LC_SETTINGS_SCHEMA_MAJOR));
    QCoreApplication::setApplicationVersion(versionStr);



    // fixme - sand - or just altenative simpler scheme mya be used...
    /*

    QCoreApplication::setApplicationVersion(versionStr);
    QString version(versionStr);
    if (version.contains("alpha") || version.contains("beta")) {
         QCoreApplication::setApplicationName("LibreCAD_DEV");
    }
    else {
      QCoreApplication::setApplicationName("LibreCAD");
    }*/

    // fixme - sand - NEED TO CHECK WHERE lc_svgicons.so is located under linux and mac!!! That's tested for Windows
    const auto appDir = app.applicationDirPath();
    const auto inconEnginesDir = appDir + "/iconengines";
    app.addLibraryPath(inconEnginesDir);

    auto applicationName = app.applicationName();
    RS_Settings::init(app.organizationName(), applicationName);

    // ALCOCAD: aggiornamento una tantum delle impostazioni salvate dalle versioni
    // precedenti (barra di stato essenziale, niente numeri sul cursore).
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 4) {
        LC_SET_ONE("Geometry", "StateOfWidgets", QString());
        LC_SET_ONE("Geometry", "DockVisibility", QString());
        LC_SET_ONE("InfoOverlayCursor", "Enabled", false);
        LC_SET_ONE("Appearance", "Language", QStringLiteral("it"));
        LC_SET_ONE("Appearance", "LanguageCmd", QStringLiteral("it"));
        LC_SET_ONE("Startup", "EnableLeftSidebar", false);
        LC_SET_ONE("Startup", "EnableCADToolbars", false);
        LC_SET_ONE("Appearance", "indicator_lines_state", false);
        LC_SET_ONE("Appearance", "indicator_shape_type", 2);
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 4);
    }
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 5) {
        // Barra spaziatrice come Invio (AutoCAD).
        LC_SET_ONE("Keyboard", "EvaluateCommandOnSpace", true);
        LC_SET_ONE("Keyboard", "ToggleFreeSnapOnSpace", false);
        LC_SET_ONE("Snap", "AdvSnapEntityCatchRange", 8);
        LC_SET_ONE("Startup", "TabMode", true); // piu' disegni aperti a schede
        LC_SET_ONE("WindowOptions", "TabPosition", static_cast<int>(RS2::North));
        LC_SET_ONE("WindowOptions", "TabShape", static_cast<int>(RS2::Rounded));
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 5);
    }
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 6) {
        LC_SET_ONE("Appearance", "ModifyOnViewChange", false); // lo zoom non modifica il disegno
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 6);
    }
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 7) {
        // Nuova disposizione: gestore layer a sinistra come AutoCAD.
        LC_SET_ONE("Geometry", "StateOfWidgets", QString());
        LC_SET_ONE("Geometry", "DockVisibility", QString());
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 7);
    }
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 8) {
        // Grip blu come AutoCAD.
        LC_SET_ONE("Colors", "start_handle", QStringLiteral("#2F7BFF"));
        LC_SET_ONE("Colors", "handle", QStringLiteral("#2F7BFF"));
        LC_SET_ONE("Colors", "end_handle", QStringLiteral("#2F7BFF"));
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 8);
    }
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 9) {
        // Opzioni dei comandi spostate in basso: disposizione da rifare.
        LC_SET_ONE("Geometry", "StateOfWidgets", QString());
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 9);
    }
    if (LC_GET_ONE_INT("ALCOCAD", "DefaultsVersion", 0) < 10) {
        // Come AutoCAD: niente indicatore dello "zero relativo", input
        // dinamico acceso.
        LC_SET_ONE("Appearance", "hideRelativeZero", true);
        LC_SET_ONE("Widgets", "DynamicInput", true);
        LC_SET_ONE("ALCOCAD", "DefaultsVersion", 10);
    }

#ifdef Q_OS_WIN
    if (!LC_GET_ONE_BOOL("ALCOCAD", "TemplateChosen", false)
        && (LC_GET_ONE_STR("Paths", "Template", "").trimmed().isEmpty()
            || LC_GET_ONE_BOOL("ALCOCAD", "TemplateFromAcad", false))) {
        const QString acadTemplate = alcoAcadQnewTemplate();
        if (!acadTemplate.isEmpty()) {
            LC_SET_ONE("Paths", "Template", acadTemplate);
            LC_SET_ONE("ALCOCAD", "TemplateFromAcad", true);
        }
    }
#endif

    QGuiApplication::setDesktopFileName("librecad");

    loadIconsStylingOptions();

    const bool first_load = LC_GET_ONE_BOOL("Startup", "FirstLoad", true);

    QList<int> argClean;

    for (int i = 1; i < argc; ++i) {
        QString argstr(argv[i]);
        const QString help0("-h"), help1("--help");
        if (help0.compare(argstr, Qt::CaseInsensitive) == 0 ||
            help1.compare(argstr, Qt::CaseInsensitive) == 0) {
            return showHelpMessage();
        }
        const QString lpDebugSwitch0("-d"),lpDebugSwitch1("--debug") ;

        if (argstr.startsWith(lpDebugSwitch0, Qt::CaseInsensitive) ||
            argstr.startsWith(lpDebugSwitch1, Qt::CaseInsensitive)) {
            argClean<<i;

            // to control the level of debugging output use --debug with level 0-6, e.g. --debug3
            // for a list of debug levels use --debug?
            // if no level follows, the debugging level is set
            argstr.remove(QRegularExpression("^"+lpDebugSwitch0));
            argstr.remove(QRegularExpression("^"+lpDebugSwitch1));
            char level = '3';
            if(argstr.size()==0){
                if(i+1<argc){
                    if(QRegularExpression(R"(\d*)").match(argv[i+1]).hasMatch()){
                        ++i;
                        qDebug()<<"reading "<<argv[i]<<" as debugging level";
                        level=argv[i][0];
                        argClean<<i;
                    }
                    else {
                        level = '3';
                    }
                }
                else {
                    level = '3'; //default to D_WARNING
                }
            }
            else {
                level = argstr.toStdString()[0];
            }

            if (!setupDebugLevel(level)) {
                return 0;
            }
        }
    }
    initSystem(argv, app);
    const bool setupAccepted = !first_load || showFirstLoadSetupDialog();

    std::unique_ptr<QSplashScreen> splash;
    const bool show_splash = LC_GET_ONE_BOOL("Startup","ShowSplash", true);

    if (show_splash){
        splash = std::make_unique<QSplashScreen>();
        updateSplash(splash);
        app.processEvents();
        RS_DEBUG->print("main: splashscreen: OK");
    }

    initFontList();
    initPatternList();
    loadTranslations();

    RS_DEBUG->print("main: creating main window..");
    QC_ApplicationWindow& appWin = *QC_ApplicationWindow::getAppWindow();
    const auto& appWindow = QC_ApplicationWindow::getAppWindow();
    if (appWindow != nullptr) {
        appWindow->fireIconsRefresh();
    }
#ifdef __APPLE__
    app.installEventFilter(&appWin);
#endif
    RS_DEBUG->print("main: setting caption");
    // ALCOCAD: titolo fisso, senza numero di versione.
    const QString mainWinTitle = QStringLiteral("ALCOCAD");

    appWin.setWindowTitle(mainWinTitle);

    RS_DEBUG->print("main: show main window");

    QSettings settings; // fixme - direct invocation of settings
    settings.beginGroup("Defaults");
    if( !settings.contains("UseQtFileOpenDialog")) {
#if defined(__linux__)
        // Default to the Qt-drawn file dialog rather than the native one:
        // on Linux the native dialog has case-insensitive-filter issues (#791).
        settings.setValue("UseQtFileOpenDialog", QVariant(1));
#else
        settings.setValue("UseQtFileOpenDialog", QVariant(0));
#endif
    }
    const bool useQtFileDialog = settings.value("UseQtFileOpenDialog").toBool();
    settings.endGroup();

    // Honor that choice for EVERY file dialog -- including the static
    // QFileDialog::getOpenFileName/getSaveFileName convenience calls, which
    // cannot take a per-dialog option. Affects dialogs created after this point.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, useQtFileDialog);

    const bool maximize = LC_GET_ONE_BOOL("Startup","Maximize", true);

    appWin.prepareWindowForShow();
    if (maximize || first_load) {
        appWin.showMaximized();
    }
    else {
        appWin.show();
    }

    // ALCOCAD: diagnostica della disposizione dei pannelli (solo con ALCOCAD_DEBUG_LAYOUT=1).
    if (qEnvironmentVariableIsSet("ALCOCAD_DEBUG_LAYOUT")) {
        QTimer::singleShot(15000, &appWin, [&appWin]() {
            qWarning() << "ALCOCAD layout: window" << appWin.size() << "min" << appWin.minimumSizeHint();
            for (QDockWidget* dock : appWin.findChildren<QDockWidget*>()) {
                qWarning() << "  dock" << dock->objectName() << "hidden" << dock->isHidden()
                           << "area" << appWin.dockWidgetArea(dock) << "geom" << dock->geometry()
                           << "min" << dock->minimumSizeHint();
            }
        });
    }

    RS_DEBUG->print("main: set focus");
    appWin.setFocus();
    RS_DEBUG->print("main: creating main window: OK");

    if (splash != nullptr){
        RS_DEBUG->print("main: updating splash");
        splash->raise();
        splash->showMessage(QObject::tr("Loading..."), Qt::AlignRight|Qt::AlignBottom, Qt::black);
        RS_DEBUG->print("main: processing events");
        qApp->processEvents();
        RS_DEBUG->print("main: updating splash: OK");
    }

    // Set LC_NUMERIC so that entering numeric values uses . as the decimal separator
    setlocale(LC_NUMERIC, "C");

    // parse command line arguments that might not need a launched program:
    // fixme - sand - add support of skipping of loading via cmdline flag
    QStringList fileList = handleArgs(argc, argv, argClean);
    fileList.append(literalFiles);
    loadFilesOnStartup(splash.get(), appWin, app, fileList);

    appWin.initCompleted();

    if (splash != nullptr) {
        splash->finish(&appWin);
        splash.release();
    }

    if (LC_ReleaseChecker::shouldCheckOnStartup(setupAccepted)) {
        appWin.checkForNewVersion();
    }
    if (first_load) {
        LC_SET_ONE("Startup", "FirstLoad", false);
    }

    return execApplication(app);
#    endif
}
#endif // BUILD_TESTS

namespace {
QString startupFilePath(const char* name) {
    return QDir::toNativeSeparators(QFileInfo(QFile::decodeName(name)).absoluteFilePath());
}
}

QStringList takeLiteralFileArguments(int& argc, char** argv) {
    QStringList files;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") != 0) {
            continue;
        }
        for (int j = i + 1; j < argc; ++j) {
            files.append(startupFilePath(argv[j]));
        }
        argc = i;
        argv[argc] = nullptr;
        break;
    }
    return files;
}

/**
 * Handles command line arguments that might not require a GUI.
 *
 * @return list of files to load on startup.
 */
QStringList handleArgs(const int argc, char** argv, const QList<int>& argClean){
    RS_DEBUG->print("main: handling args..");
    QStringList ret;

    bool doexit = false;
    for (int i = 1; i < argc; i++) {
        if (argClean.contains(i)) {
            continue;
        }
        if (argv[i][0] != '-') {
            ret.append(startupFilePath(argv[i]));
        }
        else if (std::strcmp(argv[i], "--exit") == 0) {
            doexit = true;
        }
    }
    if (doexit) {
        exit(0);
    }
    RS_DEBUG->print("main: handling args: OK");
    return ret;
}

namespace {

// Update Splash image to show "ALPHA", "BETA", and "Release Candidate"
QPixmap getSplashImage(const std::unique_ptr<QSplashScreen>& splash, const QString& label);
// Update Splash Screen
    void updateSplash(const std::unique_ptr<QSplashScreen>& splash) {
        if (splash == nullptr) {
            return;
        }

    const QString label = LCReleaseLabel();

        const QPixmap splashImage = getSplashImage(splash, label);
        splash->setPixmap(splashImage);
        splash->setAttribute(Qt::WA_DeleteOnClose);
        splash->show();
        splash->showMessage(QObject::tr("Loading.."),
                            Qt::AlignRight|Qt::AlignBottom, Qt::white);
    }

// Update Splash image to show "ALPHA", "BETA", and "Release Candidate"
    QPixmap getSplashImage(const std::unique_ptr<QSplashScreen>& splash, const QString& label)    {
        if (splash == nullptr) {
            return {};
        }

        // ALCOCAD: schermata di avvio fissa, senza etichette di versione.
        Q_UNUSED(label);
        QPixmap pixmapSplash(":/images/splash_librecad.png");
        return pixmapSplash;
    }
}
