/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_plotstyle.h"

#include <algorithm>
#include <map>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QtEndian>

namespace {
/** Percorsi dei .ctb per nome in minuscolo; i file si leggono soltanto. */
std::map<QString, QString>& files() {
    static std::map<QString, QString> found = []() {
        std::map<QString, QString> result;
        QStringList roots;
        if (const QString own = qEnvironmentVariable("ALCOCAD_PLOTSTYLES"); !own.isEmpty()) roots << own;
        if (const QString roaming = qEnvironmentVariable("APPDATA"); !roaming.isEmpty()) roots << QDir(roaming).filePath("Autodesk");
        for (const QString& root : roots) {
            QDirIterator it(root, {"*.ctb"}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                QString& known = result[QFileInfo(path).fileName().toLower()];
                if (known.isEmpty() || QFileInfo(path).lastModified() > QFileInfo(known).lastModified()) known = path;
            }
        }
        return result;
    }();
    return found;
}
}

QColor LC_PlotStyle::plotted(const Pen& pen, const QColor& object) {
    QColor c = pen.ownColor ? pen.color : object;
    if (pen.gray) {
        const int g = qGray(c.rgb());
        c = QColor(g, g, g);
    }
    if (pen.screen < 100) {
        const double k = std::clamp(pen.screen, 0, 100) / 100.0;
        const auto fade = [k](const int v) { return int(255.0 - (255.0 - v) * k); };
        c = QColor(fade(c.red()), fade(c.green()), fade(c.blue()));
    }
    return c;
}

void LC_PlotStyle::addFolder(const QString& folder) {
    QDirIterator it(folder, {"*.ctb"}, QDir::Files);
    while (it.hasNext()) {
        const QString path = it.next();
        // Quelle installate hanno la precedenza.
        files().try_emplace(QFileInfo(path).fileName().toLower(), path);
    }
}

QStringList LC_PlotStyle::names() {
    QStringList result{"monochrome.ctb", "grayscale.ctb"};
    for (const auto& [name, path] : files()) {
        if (!result.contains(name)) result << QFileInfo(path).fileName();
    }
    std::sort(result.begin(), result.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return result;
}

std::shared_ptr<const LC_PlotStyle> LC_PlotStyle::load(const QString& name) {
    const QString key = name.toLower();
    if (const auto it = files().find(key); it != files().end()) {
        QFile file(it->second);
        if (file.open(QIODevice::ReadOnly)) {
            if (auto style = parse(file.readAll())) return style;
        }
    }
    auto style = std::make_shared<LC_PlotStyle>();
    if (key == "monochrome.ctb") {
        for (Pen& p : style->m_pens) {
            p.ownColor = true;
            p.color = Qt::black;
        }
    } else if (key == "grayscale.ctb") {
        for (Pen& p : style->m_pens) p.gray = true;
    } else {
        return nullptr;
    }
    return style;
}

std::shared_ptr<const LC_PlotStyle> LC_PlotStyle::parse(const QByteArray& file) {
    // Intestazione di 60 byte, poi zlib (72 nei file scritti da certi programmi a 64 bit).
    if (file.size() < 64 || !file.startsWith("PIAFILEVERSION")) return nullptr;
    QString text;
    for (const int start : {60, 72}) {
        if (file.at(start) != 'x' && file.at(start) != 'H') continue;
        QByteArray packed(4, '\0');
        qToBigEndian<quint32>(256U * 1024U, packed.data());  // solo un'indicazione: qUncompress ingrandisce da se'
        text = QString::fromLatin1(qUncompress(packed + file.mid(start)));
        if (!text.isEmpty()) break;
    }
    if (text.isEmpty()) return nullptr;

    auto style = std::make_shared<LC_PlotStyle>();
    std::map<int, double> weights;
    std::map<int, QHash<QString, QString>> pens;
    QStringList path;
    for (const QString& raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        if (line.endsWith('{')) {
            path << line.chopped(1).trimmed();
            continue;
        }
        if (line == "}") {
            if (!path.isEmpty()) path.removeLast();
            continue;
        }
        const QString key = line.section('=', 0, 0).trimmed();
        const QString value = line.section('=', 1).trimmed();
        if (path.size() == 2 && path[0] == "plot_style") pens[path[1].toInt()][key] = value;
        else if (path.size() == 1 && path[0] == "custom_lineweight_table") weights[key.toInt()] = value.toDouble();
    }
    if (pens.empty()) return nullptr;
    for (const auto& [index, values] : pens) {
        const int aci = index + 1;  // nel file si comincia dal colore 1
        if (aci < 1 || aci > 255) continue;
        Pen& p = style->m_pens[static_cast<size_t>(aci)];
        const auto color = static_cast<quint32>(values.value("color", "-1").toInt());
        // Byte alto: 0xC2 colore vero, 0xC3 indice; -1 e 0xC3FFFFFF = colore dell'oggetto.
        if (color != 0xFFFFFFFFU && color != 0xC3FFFFFFU) {
            p.ownColor = true;
            p.color = QColor(int(color >> 16 & 0xFF), int(color >> 8 & 0xFF), int(color & 0xFF));
        }
        p.gray = (values.value("color_policy", "0").toInt() & 2) != 0;
        p.screen = values.value("screen", "100").toInt();
        const int weight = values.value("lineweight", "0").toInt();
        if (const auto it = weights.find(weight); weight > 0 && it != weights.end()) p.width = it->second;
    }
    return style;
}
