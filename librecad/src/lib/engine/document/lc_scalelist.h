/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#ifndef LC_SCALELIST_H
#define LC_SCALELIST_H

#include <algorithm>
#include <cmath>
#include <vector>

#include <QHash>
#include <QList>
#include <QString>

#include "rs_graphic.h"

namespace lc_acad {
/** Voce dell'elenco scale del disegno (ACAD_SCALELIST): unita' di carta per unita' di disegno. */
struct Scale {
    QString name;
    double factor = 1.0;
};

/** Le scale del disegno, nell'ordine del file; se mancano, quelle metriche di AutoCAD. */
inline QList<Scale> drawingScales(const RS_Graphic* graphic) {
    QList<Scale> list;
    const auto known = [&list](const QString& name) {
        for (const Scale& s : list) {
            if (s.name.compare(name, Qt::CaseInsensitive) == 0) return true;
        }
        return false;
    };
    if (graphic != nullptr) {
        const auto& metadata = graphic->dwgAdvancedMetadata();
        // L'ordine e' quello del dizionario ACAD_SCALELIST (A0, A1, ...).
        QHash<quint32, int> order;
        for (const auto& root : metadata.dictionaries()) {
            for (const auto& entry : root.entries) {
                if (entry.name != "ACAD_SCALELIST") continue;
                for (const auto& dictionary : metadata.dictionaries()) {
                    if (dictionary.handle != entry.handle) continue;
                    int index = 0;
                    for (const auto& item : dictionary.entries) order.insert(item.handle, index++);
                }
            }
        }
        std::vector<const LC_DwgAdvancedMetadata::ScaleRecord*> records;
        for (const auto& record : metadata.scales()) records.push_back(&record);
        std::stable_sort(records.begin(), records.end(), [&order](const auto* a, const auto* b) {
            return order.value(a->handle, 1 << 30) < order.value(b->handle, 1 << 30);
        });
        for (const auto* item : records) {
            const auto& record = *item;
            const QString name = QString::fromUtf8(record.name.c_str()).trimmed();
            if (name.isEmpty() || !(record.paperUnits > 0.0) || !(record.drawingUnits > 0.0) || known(name)) continue;
            list.append({name, record.paperUnits / record.drawingUnits});
        }
    }
    if (list.isEmpty()) {
        for (const int n : {1, 2, 4, 5, 8, 10, 16, 20, 25, 30, 40, 50, 75, 100, 200, 250, 500, 1000, 2000, 5000})
            list.append({QStringLiteral("1:%1").arg(n), 1.0 / n});
        for (const int n : {2, 4, 8, 10, 100}) list.append({QStringLiteral("%1:1").arg(n), n * 1.0});
    }
    return list;
}

/** Nome della scala con quel fattore, vuoto se non e' in elenco. */
inline QString scaleName(const QList<Scale>& list, const double factor, const QString& hint = {}) {
    for (const Scale& s : list) {
        if (!hint.isEmpty() && s.name == hint && std::abs(s.factor - factor) <= 1.0e-6 * s.factor) return s.name;
    }
    for (const Scale& s : list) {
        if (std::abs(s.factor - factor) <= 1.0e-6 * s.factor) return s.name;
    }
    return {};
}
}

#endif // LC_SCALELIST_H
