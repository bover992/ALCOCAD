/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_plotters.h"

#include <algorithm>
#include <cmath>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>
#include <QtEndian>

namespace {
/** Testo "chiave{ ... }" dei .pc3/.pmp fino ad AutoCAD 2023. */
QVariantMap parseBlocks(const QStringList& lines, int& at) {
    QVariantMap map;
    while (at < lines.size()) {
        const QString line = lines.at(at++).trimmed();
        if (line == "}") break;
        if (line.endsWith('{')) {
            const QString key = line.chopped(1).trimmed();
            map.insert(key, parseBlocks(lines, at));
        } else if (const int eq = line.indexOf('='); eq > 0) {
            QString value = line.mid(eq + 1);
            if (value.startsWith('"')) value.remove(0, 1);
            map.insert(line.left(eq).trimmed(), value);
        }
    }
    return map;
}

QVariantMap readPia(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray raw = file.readAll();
    if (!raw.startsWith("PIAFILEVERSION")) return {};
    if (raw.left(40).contains(",json")) {
        const QByteArray json = raw.mid(raw.indexOf('{'));
        QJsonParseError error;
        QJsonDocument doc = QJsonDocument::fromJson(json, &error);
        if (doc.isNull()) doc = QJsonDocument::fromJson(QString::fromLatin1(json).toUtf8());
        return doc.object().toVariantMap().value("data").toMap();
    }
    for (const int start : {60, 72}) {
        if (raw.size() <= start || (raw.at(start) != 'x' && raw.at(start) != 'H')) continue;
        QByteArray packed(4, '\0');
        qToBigEndian<quint32>(256U * 1024U, packed.data());
        const QString text = QString::fromLatin1(qUncompress(packed + raw.mid(start)));
        if (text.isEmpty()) continue;
        int at = 0;
        return parseBlocks(text.split('\n'), at);
    }
    return {};
}

// "297.0 (  ...)" nei file vecchi: il resto e' una codifica del numero.
double number(const QVariant& v) { return v.toString().section(' ', 0, 0).toDouble(); }

QList<lc_acad::Sheet> sheetsOf(const QVariantMap& pmp) {
    const QVariantMap media = pmp.value("udm").toMap().value("media").toMap();
    QHash<QString, QSizeF> bounds;
    for (const QVariant& v : media.value("description").toMap()) {
        const QVariantMap d = v.toMap();
        bounds.insert(d.value("name").toString(), QSizeF(number(d.value("media_bounds_urx")), number(d.value("media_bounds_ury"))));
    }
    const QVariantMap sizes = media.value("size").toMap();
    QStringList keys = sizes.keys();
    std::sort(keys.begin(), keys.end(), [](const QString& a, const QString& b) { return a.toInt() < b.toInt(); });
    QList<lc_acad::Sheet> result;
    for (const QString& key : keys) {
        const QVariantMap s = sizes.value(key).toMap();
        lc_acad::Sheet sheet;
        sheet.name = s.value("name").toString();
        sheet.label = s.value("localized_name").toString();
        sheet.size = bounds.value(s.value("media_description_name").toString());
        if (sheet.size.isEmpty()) continue;
        if (sheet.label.isEmpty()) sheet.label = sheet.name;
        // Il nome scritto a mano puo' non corrispondere alla misura vera.
        const QString w = QString::number(sheet.size.width(), 'f', 0), h = QString::number(sheet.size.height(), 'f', 0);
        if (!sheet.label.contains(w) || !sheet.label.contains(h)) {
            sheet.label = sheet.label.section(" - ", 0, 0) + QStringLiteral(" - %1 x %2 mm").arg(w, h);
        }
        result << sheet;
    }
    return result;
}

constexpr struct { const char* name; double w, h; } FORMATS[] = {
    {"A4", 210, 297}, {"A3", 297, 420}, {"A2", 420, 594}, {"A1", 594, 841}, {"A0", 841, 1189}};
}

QList<lc_acad::Plotter> lc_acad::pdfPlotters(const QString& folder) {
    static QHash<QString, QList<Plotter>> cache;
    if (const auto it = cache.constFind(folder); it != cache.constEnd()) return *it;
    QStringList roots;
    if (!folder.isEmpty()) {
        for (const char* sub : {"PlotCfgs", "Plotters"}) {
            if (const QDir d(QDir(folder).filePath(sub)); d.exists()) roots << d.path();
        }
    }
    if (const QString own = qEnvironmentVariable("ALCOCAD_PLOTSTYLES"); !own.isEmpty()) roots << own;
    if (const QString roaming = qEnvironmentVariable("APPDATA"); !roaming.isEmpty()) roots << QDir(roaming).filePath("Autodesk");
    QHash<QString, QString> pc3, pmp;
    for (const QString& root : std::as_const(roots)) {
        QDirIterator it(root, {"*.pc3", "*.pmp"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            const QFileInfo info(path);
            QHash<QString, QString>& known = info.suffix().compare("pmp", Qt::CaseInsensitive) == 0 ? pmp : pc3;
            QString& slot = known[info.fileName().toLower()];
            if (slot.isEmpty() || info.lastModified() > QFileInfo(slot).lastModified()) slot = path;
        }
    }
    QList<Plotter> result;
    for (const QString& path : std::as_const(pc3)) {
        const QVariantMap meta = readPia(path).value("meta").toMap();
        if (meta.value("canonical_model_name").toString().compare("pdf", Qt::CaseInsensitive) != 0) continue;
        const QString model = meta.value("user_defined_model_pathname").toString().replace('\\', '/').section('/', -1).toLower();
        if (model.isEmpty() || !pmp.contains(model)) continue;
        Plotter p{QFileInfo(path).fileName(), sheetsOf(readPia(pmp.value(model)))};
        if (!p.sheets.isEmpty()) result << p;
    }
    std::sort(result.begin(), result.end(), [](const Plotter& a, const Plotter& b) { return a.file.compare(b.file, Qt::CaseInsensitive) < 0; });
    cache.insert(folder, result);
    return result;
}

QString lc_acad::sheetName(const double width, const double height) {
    const double lo = std::min(width, height), hi = std::max(width, height);
    const QString size = QStringLiteral("%1 x %2 mm").arg(QString::number(width, 'f', std::abs(width - std::round(width)) < 0.05 ? 0 : 1),
                                                          QString::number(height, 'f', std::abs(height - std::round(height)) < 0.05 ? 0 : 1));
    for (const auto& f : FORMATS) {
        if (std::abs(lo - f.w) < 1.5 && std::abs(hi - f.h) < 1.5) return QStringLiteral("%1 (%2)").arg(QLatin1String(f.name), size);
    }
    // Un lato normale e l'altro piu' lungo: il formato allungato delle tavole.
    for (const auto& f : FORMATS) {
        if (std::abs(lo - f.w) < 1.5 && hi > f.h) return QCoreApplication::translate("LC_AcadPlotDialog", "%1 allungato (%2)").arg(QLatin1String(f.name), size);
    }
    return size;
}

QString lc_acad::canonicalSheet(const double width, const double height) {
    const double lo = std::min(width, height), hi = std::max(width, height);
    const QString w = QString::number(width, 'f', 2), h = QString::number(height, 'f', 2);
    for (const auto& f : FORMATS) {
        if (std::abs(lo - f.w) < 0.6 && std::abs(hi - f.h) < 0.6) return QStringLiteral("ISO_full_bleed_%1_(%2_x_%3_MM)").arg(QLatin1String(f.name), w, h);
    }
    return QStringLiteral("UserDefinedMetric (%1 x %2mm)").arg(w, h);
}
