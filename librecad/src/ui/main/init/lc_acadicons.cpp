/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadicons.h"

#include <QHash>
#include <QPainter>
#include <QPixmap>
#include <QStringList>
#include <QSvgRenderer>

namespace {
struct Entry { const char* name; const char* data; };
constexpr Entry TABLE[] = {
#include "lc_acadicons_table.inc"
};

QString colorOf(const QChar type) {
    switch (type.toLower().unicode()) {
        case 'b': case 'd': return QStringLiteral("#6cb9f0");
        case 'g': return QStringLiteral("#5fcf86");
        case 'y': return QStringLiteral("#f2c04b");
        case 'r': return QStringLiteral("#ee6a5a");
        case 'k': return QStringLiteral("#3b4453");
        default:  return QStringLiteral("#e6e8ec");
    }
}

QString shape(const QString& body) {
    // C cerchio (cx,cy,r), E ellisse (cx,cy,rx,ry), altrimenti percorso SVG.
    if (body.startsWith('C') || body.startsWith('E')) {
        const QStringList v = body.mid(1).split(',');
        if (body.startsWith('C') && v.size() == 3)
            return QStringLiteral("<circle cx='%1' cy='%2' r='%3' ").arg(v[0], v[1], v[2]);
        if (body.startsWith('E') && v.size() == 4)
            return QStringLiteral("<ellipse cx='%1' cy='%2' rx='%3' ry='%4' ").arg(v[0], v[1], v[2], v[3]);
    }
    return QStringLiteral("<path d='%1' ").arg(body);
}

QByteArray toSvg(const QString& data, const double stroke) {
    QString s = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'>");
    for (const QString& part : data.split(';', Qt::SkipEmptyParts)) {
        const QChar type = part.at(0);
        const QString body = part.mid(2);
        const QString color = colorOf(type);
        if (type == 'd' || type == 'o') {
            for (const QString& p : body.split(' ', Qt::SkipEmptyParts)) {
                const QStringList xy = p.split(',');
                if (xy.size() != 2) continue;
                s += QStringLiteral("<rect x='%1' y='%2' width='4.4' height='4.4' fill='%3'/>")
                         .arg(xy[0].toDouble() - 2.2).arg(xy[1].toDouble() - 2.2).arg(color);
            }
        } else if (type.isUpper()) {
            s += shape(body) + QStringLiteral("fill='%1' fill-rule='evenodd' stroke='#3b4453' stroke-width='0.7'/>").arg(color);
        } else {
            s += shape(body) + QStringLiteral("fill='none' stroke='%1' stroke-width='%2' %3/>")
                     .arg(color).arg(stroke).arg(type == 't' ? QStringLiteral(" stroke-dasharray='3 3.4'") : QStringLiteral(" stroke-linecap='square'"));
        }
    }
    return (s + QStringLiteral("</svg>")).toUtf8();
}
}

QStringList lc_acad::iconNames() {
    QStringList names;
    for (const Entry& e : TABLE) names << QString::fromLatin1(e.name);
    return names;
}

QIcon lc_acad::icon(const QString& actionName) {
    static QHash<QString, QIcon> cache;
    const auto it = cache.constFind(actionName);
    if (it != cache.cend()) return it.value();
    QIcon icon;
    for (const Entry& e : TABLE) {
        if (actionName != QLatin1String(e.name)) continue;
        for (const int size : {16, 20, 24, 32, 40, 48, 64, 96}) {
            // Tratto di circa un pixel e mezzo a ogni misura.
            QSvgRenderer renderer(toSvg(QString::fromUtf8(e.data), qBound(1.1, 32.0 * 1.35 / size, 2.2)));
            QPixmap pm(size, size);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            renderer.render(&p);
            p.end();
            icon.addPixmap(pm);
            QPixmap off(size, size);
            off.fill(Qt::transparent);
            QPainter q(&off);
            q.setOpacity(0.35);
            q.drawPixmap(0, 0, pm);
            q.end();
            icon.addPixmap(off, QIcon::Disabled);
        }
        break;
    }
    cache.insert(actionName, icon);
    return icon;
}
