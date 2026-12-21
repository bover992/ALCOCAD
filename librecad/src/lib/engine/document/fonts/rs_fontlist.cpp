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

#include "rs_fontlist.h"

#include <QFileInfo>
#include <QStandardPaths>
#include <QHash>
#include <QDirIterator>
#include <QDir>
#include <QLocale>
#include <QString>
#include <iostream>

#include "rs_debug.h"
#include "rs_font.h"
#include "rs_system.h"

RS_FontList* RS_FontList::m_uniqueInstance = nullptr;

RS_FontList* RS_FontList::instance() {
    if (m_uniqueInstance == nullptr) {
        m_uniqueInstance = new RS_FontList();
    }
    return m_uniqueInstance;
}

/**
 * Initializes the font list by creating empty RS_Font
 * objects, one for each font that could be found.
 */
void RS_FontList::init() {
    RS_DEBUG->print("RS_FontList::initFonts");

    QStringList list = RS_SYSTEM->getNewFontList();
    list.append(RS_SYSTEM->getFontList());
    QHash<QString, int> added; //used to remember added fonts (avoid duplication)

    for (const auto& i : list) {
        RS_DEBUG->print(RS_Debug::D_ERROR, "font: %s:", i.toLatin1().data());

        QFileInfo fi(i);
        if (!added.contains(fi.baseName())) {
            m_fonts.emplace_back(new RS_Font(fi.baseName()));
            added.insert(fi.baseName(), 1);
        }

        RS_DEBUG->print(RS_Debug::D_ERROR, "base: %s", fi.baseName().toLatin1().data());
    }
}

size_t RS_FontList::countFonts() const {
    return m_fonts.size();
}

std::vector<std::unique_ptr<RS_Font>>::const_iterator RS_FontList::begin() const {
    return m_fonts.begin();
}

std::vector<std::unique_ptr<RS_Font>>::const_iterator RS_FontList::end() const {
    return m_fonts.end();
}

/**
 * Removes all m_fonts in the fontlist.
 */
void RS_FontList::clearFonts() {
    m_fonts.clear();
}

/**
 * @return Pointer to the font with the given name or
 * \p NULL if no such font was found. The font will be loaded into
 * memory if it's not already.
 */
RS_Font* RS_FontList::requestFont(const QString& name) {
    RS_DEBUG->print("RS_FontList::requestFont %s", name.toLatin1().data());

    QString name2 = name.toLower();
    RS_Font* foundFont = nullptr;

    if (name.isEmpty()) {
        return foundFont;
    }

    // QCAD 1 compatibility:
    if (name2.contains('#') && name2.contains('_')) {
        name2 = name2.left(name2.indexOf('_'));
    }
    else if (name2.contains('#')) {
        name2 = name2.left(name2.indexOf('#'));
    }

    name2 = resolveFontName(name2);

    RS_DEBUG->print("name2: %s", name2.toLatin1().data());

    // Search our list of available fonts:
    for (const auto& f : m_fonts) {
        if (f->getFileName().toLower() == name2) {
            // Make sure this font is loaded into memory:
            f->loadFont();
            foundFont = f.get();
            break;
        }
    }

    // ALCOCAD: nome di uno stile di testo del disegno -> il suo font.
    if (foundFont == nullptr) {
        const auto it = m_styleFonts.find(name2);
        if (it != m_styleFonts.end()) {
            const QString fontFile = it->second;
            const QString base = QFileInfo(fontFile).completeBaseName().toLower();
            for (const auto& f : m_fonts) {
                if (!f->isTrueType() && f->getFileName().toLower() == base && !isFallbackOnlyFont(base)) {
                    f->loadFont();
                    foundFont = f.get();
                    break;
                }
            }
            if (foundFont == nullptr) {
                foundFont = requestTrueTypeFont(fontFile);
            }
        }
    }
    // ALCOCAD: nome di un font TrueType (es. "calibri" o "calibri.ttf").
    if (foundFont == nullptr && name2 != "standard") {
        foundFont = requestTrueTypeFont(name2);
    }

    if ((foundFont == nullptr) && name != "standard") {
        foundFont = requestFont("standard");
    }

    return foundFont;
}

void RS_FontList::registerStyleFont(const QString& styleName, const QString& fontFile) {
    if (styleName.isEmpty() || fontFile.trimmed().isEmpty()) {
        return;
    }
    m_styleFonts[styleName.toLower()] = fontFile.trimmed();
}

QString RS_FontList::findTrueTypeFont(const QString& fontFile) {
    static QHash<QString, QString> cache;
    QString file = QFileInfo(fontFile).fileName().toLower();
    if (file.isEmpty()) {
        return {};
    }
    if (cache.contains(file)) {
        return cache.value(file);
    }
    QStringList names;
    if (file.endsWith(QStringLiteral(".ttf")) || file.endsWith(QStringLiteral(".otf")) ||
        file.endsWith(QStringLiteral(".ttc"))) {
        names << file;
    } else if (!file.contains(QLatin1Char('.'))) {
        names << file + QStringLiteral(".ttf") << file + QStringLiteral(".otf") << file + QStringLiteral(".ttc");
    } else {
        cache.insert(file, QString());
        return {};
    }
    QStringList dirs;
    const QString windir = QString::fromLocal8Bit(qgetenv("WINDIR"));
    dirs << (windir.isEmpty() ? QStringLiteral("C:/Windows") : windir) + QStringLiteral("/Fonts");
    const QString local = QString::fromLocal8Bit(qgetenv("LOCALAPPDATA"));
    if (!local.isEmpty()) {
        dirs << local + QStringLiteral("/Microsoft/Windows/Fonts");
    }
    dirs << QStandardPaths::standardLocations(QStandardPaths::FontsLocation);
    dirs << QStringLiteral("/usr/share/fonts") << QStringLiteral("/usr/local/share/fonts");
    QString found;
    for (const QString& d : std::as_const(dirs)) {
        if (d.isEmpty() || !QDir(d).exists()) {
            continue;
        }
        QDirIterator it(d, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            if (names.contains(it.fileName().toLower())) {
                found = path;
                break;
            }
        }
        if (!found.isEmpty()) {
            break;
        }
    }
    if (found.isEmpty()) {
        // Sostituti con le stesse metriche quando il font originale manca.
        static const QHash<QString, QString> substitutes{
            {QStringLiteral("calibri"), QStringLiteral("carlito-regular.ttf")},
            {QStringLiteral("arial"), QStringLiteral("liberationsans-regular.ttf")},
            {QStringLiteral("times"), QStringLiteral("liberationserif-regular.ttf")},
            {QStringLiteral("cour"), QStringLiteral("liberationmono-regular.ttf")}};
        const QString base = QFileInfo(file).completeBaseName();
        const QString sub = substitutes.value(base);
        if (!sub.isEmpty() && sub != file) {
            found = findTrueTypeFont(sub);
        }
    }
    cache.insert(file, found);
    return found;
}

RS_Font* RS_FontList::requestTrueTypeFont(const QString& fontFile) {
    const QString key = QStringLiteral("ttf:") + QFileInfo(fontFile).fileName().toLower();
    for (const auto& f : m_fonts) {
        if (f->isTrueType() && f->getFileName() == key) {
            return f.get();
        }
    }
    const QString path = findTrueTypeFont(fontFile);
    if (path.isEmpty()) {
        return nullptr;
    }
    auto font = std::make_unique<RS_Font>(key);
    if (!font->loadTrueType(path)) {
        return nullptr;
    }
    RS_Font* result = font.get();
    m_fonts.push_back(std::move(font));
    return result;
}

QString RS_FontList::resolveFontName(const QString& name) {
    // The OpenGost fonts were renamed, as their licence reserves the OpenGost
    // names; drawings made before still name the old files.
    static const QHash<QString, QString> renamedFonts{
        {QStringLiteral("opengosttypea-regular"), QStringLiteral("lc_gost-outline-narrow")},
        {QStringLiteral("opengosttypeb-regular"), QStringLiteral("lc_gost-outline-wide")}};
    return renamedFonts.value(name.toLower(), name);
}

bool RS_FontList::isFallbackOnlyFont(const QString& fileName) {
    // unicode_scripts holds the scripts traced from the Noto fonts, which the
    // SIL Open Font License keeps out of the GPL fonts; it has no Latin
    // letters, digits or punctuation of its own.
    return fileName.compare(QStringLiteral("unicode_scripts"), Qt::CaseInsensitive) == 0;
}

// The font that draws letter: font itself, the fallback font, or font with
// letter replaced by U+FFFD.
RS_Font* RS_FontList::fontForLetter(RS_Font& font, QString& letter) {
    if (font.findLetter(letter) == nullptr) {
        for (const auto& f : m_fonts) {
            if (isFallbackOnlyFont(f->getFileName()) && f->loadFont() && f->findLetter(letter) != nullptr) {
                return f.get();
            }
        }
        letter = QChar(0xfffd);
    }
    return &font;
}

QString RS_FontList::getDefaultFont() {
    const QLocale loc = QLocale::system();
    const QLocale::Script script = loc.script();

    switch (script) {
        case QLocale::ArabicScript:
            return "amiri-regular";
        case QLocale::CyrillicScript:
            return "OpenGostTypeA-Regular";
        case QLocale::GreekScript:
            return "greeks";
        case QLocale::JapaneseScript:
            return "kochigothic";
        case QLocale::HangulScript:
            return "kst32b";
        case QLocale::SimplifiedHanScript:
        case QLocale::TraditionalHanScript:
            return "unicode";
        default:
            return "unicode";
    }
}

/**
 * Dumps the m_fonts to stdout.
 */
std::ostream& operator <<(std::ostream& os, const RS_FontList& l) {
    os << "Fontlist: \n";
    for (const auto& f : l.m_fonts) {
        os << *f << "\n";
    }

    return os;
}
