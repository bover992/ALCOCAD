/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_patlibrary.h"

#include <algorithm>
#include <cmath>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStringConverter>

#include "rs_math.h"

namespace {
RS_Vector turned(const RS_Vector& v, const double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {c * v.x - s * v.y, s * v.x + c * v.y};
}

/** Motivi geometrici di base, in millimetri: ci sono anche dove AutoCAD non e' installato. */
constexpr auto BUILTIN = R"(
*ANGLE
0, 0,0, 0,6.985, 5.08,-1.905
90, 0,0, 0,6.985, 5.08,-1.905
*ANSI31
45, 0,0, 0,3.175
*ANSI32
45, 0,0, 0,9.525
45, 4.490128053,0, 0,9.525
*ANSI33
45, 0,0, 0,6.35
45, 4.490128053,0, 0,6.35, 3.175,-1.5875
*ANSI34
45, 0,0, 0,19.05
45, 4.490128053,0, 0,19.05
45, 8.980256106,0, 0,19.05
45, 13.470384159,0, 0,19.05
*ANSI35
45, 0,0, 0,6.35
45, 4.490128053,0, 0,6.35, 7.9375,-1.5875,0,-1.5875
*ANSI36
45, 0,0, 5.55625,3.175, 7.9375,-1.5875,0,-1.5875
*ANSI37
45, 0,0, 0,3.175
135, 0,0, 0,3.175
*ANSI38
45, 0,0, 0,3.175
135, 0,0, 6.35,3.175, 7.9375,-4.7625
*BRICK
0, 0,0, 0,6.35
90, 0,0, 0,12.7, 6.35,-6.35
90, 6.35,0, 0,12.7, -6.35,6.35
*DASH
0, 0,0, 3.175,3.175, 3.175,-3.175
*DOTS
0, 0,0, 0.79375,1.5875, 0,-1.5875
*HEX
0, 0,0, 0,5.499261314, 3.175,-6.35
120, 0,0, 0,5.499261314, 3.175,-6.35
60, 3.175,0, 0,5.499261314, 3.175,-6.35
*HONEY
0, 0,0, 4.7625,2.749630657, 3.175,-6.35
120, 0,0, 4.7625,2.749630657, 3.175,-6.35
60, 0,0, 4.7625,2.749630657, -6.35,3.175
*ISO02W100
0, 0,0, 0,5, 12,-3
*ISO03W100
0, 0,0, 0,5, 12,-18
*ISO04W100
0, 0,0, 0,5, 24,-3,0.5,-3
*ISO07W100
0, 0,0, 0,5, 0.5,-3
*LINE
0, 0,0, 0,3.175
*NET
0, 0,0, 0,3.175
90, 0,0, 0,3.175
*NET3
0, 0,0, 0,3.175
60, 0,0, 0,3.175
120, 0,0, 0,3.175
*PLAST
0, 0,0, 0,6.35
0, 0,0.79375, 0,6.35
0, 0,1.5875, 0,6.35
*SQUARE
0, 0,0, 0,3.175, 3.175,-3.175
90, 0,0, 0,3.175, 3.175,-3.175
*STEEL
45, 0,0, 0,3.175
45, 0,1.5875, 0,3.175
)";

QString readText(const QString& path) {
    QFile file(path);
    if (file.size() > 8 * 1024 * 1024 || !file.open(QIODevice::ReadOnly)) return {};
    const QByteArray raw = file.readAll();
    if (raw.startsWith("\xff\xfe")) return QStringDecoder(QStringDecoder::Utf16LE)(raw);
    return QString::fromLatin1(raw);
}
}

LC_HatchFamily LC_HatchFamily::placed(const double turn, const double scale) const {
    LC_HatchFamily r;
    r.angle = angle + turn;
    r.base = turned(base, turn) * scale;
    r.offset = turned(offset, turn) * scale;
    r.dashes = dashes;
    for (double& d : r.dashes) d *= std::abs(scale);
    return r;
}

std::map<QString, LC_HatchFamilies> LC_PatLibrary::parse(const QString& text) {
    std::map<QString, LC_HatchFamilies> result;
    LC_HatchFamilies* current = nullptr;
    for (const QString& raw : text.split('\n')) {
        const QString line = raw.section(';', 0, 0).trimmed();
        if (line.isEmpty()) continue;
        if (line.startsWith('*')) {
            const QString name = line.mid(1).section(',', 0, 0).trimmed().toUpper();
            current = name.isEmpty() ? nullptr : &result[name];
            if (current != nullptr) current->clear();
            continue;
        }
        if (current == nullptr) continue;
        std::vector<double> v;
        bool ok = true;
        for (const QString& field : line.split(',')) {
            if (field.trimmed().isEmpty()) continue;
            v.push_back(field.trimmed().toDouble(&ok));
            if (!ok) break;
        }
        if (!ok || v.size() < 5 || std::abs(v[4]) < 1.0e-9) continue;
        LC_HatchFamily f;
        f.angle = RS_Math::deg2rad(v[0]);
        f.base = {v[1], v[2]};
        f.offset = turned({v[3], v[4]}, f.angle);
        f.dashes.assign(v.begin() + 5, v.end());
        current->push_back(std::move(f));
    }
    for (auto it = result.begin(); it != result.end();) it = it->second.empty() ? result.erase(it) : std::next(it);
    return result;
}

LC_PatLibrary::LC_PatLibrary() : m_patterns(parse(QString::fromLatin1(BUILTIN))) {
#ifdef Q_OS_WIN
    // Se sul PC c'e' AutoCAD si leggono (senza toccarli) anche i motivi delle sue cartelle.
    const QString roaming = qEnvironmentVariable("APPDATA");
    if (!roaming.isEmpty()) {
        QStringList files;
        QDirIterator it(QDir(roaming).filePath("Autodesk"), {"*.pat"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) files << it.next();
        // Prima quelli metrici; a parita' di nome vale il primo.
        std::stable_sort(files.begin(), files.end(), [](const QString& a, const QString& b) {
            const auto rank = [](const QString& f) {
                const QString n = f.section('/', -1).toLower();
                return n.endsWith("iso.pat") ? 0 : (n == "acad.pat" || n == "acadlt.pat") ? 2 : 1;
            };
            return rank(a) < rank(b);
        });
        for (const QString& path : files) {
            for (auto& [name, families] : parse(readText(path))) m_patterns.try_emplace(name, std::move(families));
        }
    }
#endif
}

const LC_PatLibrary& LC_PatLibrary::instance() {
    static const LC_PatLibrary library;
    return library;
}

const LC_HatchFamilies& LC_PatLibrary::families(const QString& name) const {
    static const LC_HatchFamilies none;
    const auto it = m_patterns.find(name.trimmed().toUpper());
    return it != m_patterns.end() ? it->second : none;
}

QStringList LC_PatLibrary::names() const {
    QStringList result;
    for (const auto& entry : m_patterns) result << entry.first;
    return result;
}
