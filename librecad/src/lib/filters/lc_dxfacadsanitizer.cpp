/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_dxfacadsanitizer.h"

#include <QFile>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <cmath>
#include <vector>

namespace {
struct Tag {
    QByteArray code;  // riga del codice cosi' com'e' (con spazi)
    QByteArray value; // riga del valore cosi' com'e'
    int c = -1;       // codice numerico
};

struct Rec {
    int begin = 0;
    int end = 0;
    QByteArray type;
    QByteArray section;
    QByteArray handle;
    QByteArray owner;
};

QByteArray upperTrim(const QByteArray& v) {
    return v.trimmed().toUpper();
}
}

namespace lc_dxf {

int sanitizeForAutoCAD(const QString& path) {
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        return -1;
    }
    const QByteArray data = in.readAll();
    in.close();
    QList<QByteArray> lines = data.split('\n');
    if (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }
    std::vector<Tag> tags;
    tags.reserve(static_cast<size_t>(lines.size() / 2 + 1));
    for (int i = 0; i + 1 < lines.size(); i += 2) {
        Tag t;
        t.code = lines.at(i);
        t.value = lines.at(i + 1);
        if (t.code.endsWith('\r')) t.code.chop(1);
        if (t.value.endsWith('\r')) t.value.chop(1);
        bool ok = false;
        t.c = t.code.trimmed().toInt(&ok);
        if (!ok) {
            return -1; // non e' un DXF ASCII leggibile: non si tocca
        }
        tags.push_back(std::move(t));
    }
    // Record: da un codice 0 al successivo.
    std::vector<Rec> recs;
    QByteArray section;
    for (int i = 0; i < static_cast<int>(tags.size()); ++i) {
        if (tags[i].c != 0) {
            continue;
        }
        if (!recs.empty()) {
            recs.back().end = i;
        }
        Rec r;
        r.begin = i;
        r.type = tags[i].value.trimmed();
        if (r.type == "SECTION" && i + 1 < static_cast<int>(tags.size())) {
            section = tags[i + 1].value.trimmed();
        }
        r.section = section;
        if (r.type == "ENDSEC") {
            section.clear();
        }
        recs.push_back(r);
    }
    if (recs.empty()) {
        return 0;
    }
    recs.back().end = static_cast<int>(tags.size());
    for (Rec& r : recs) {
        for (int k = r.begin + 1; k < std::min(r.end, r.begin + 3); ++k) {
            if (tags[k].c == 5 || tags[k].c == 105) {
                r.handle = upperTrim(tags[k].value);
                break;
            }
        }
        bool inGroup = false;
        for (int k = r.begin + 1; k < r.end; ++k) {
            if (tags[k].c == 102) {
                inGroup = tags[k].value.trimmed().startsWith('{');
                continue;
            }
            if (tags[k].c == 330 && !inGroup) {
                r.owner = upperTrim(tags[k].value);
                break;
            }
        }
    }
    const int n = static_cast<int>(recs.size());
    std::vector<bool> removed(static_cast<size_t>(n), false);
    QSet<QByteArray> blockNames;
    for (const Rec& r : recs) {
        if (r.type == "BLOCK_RECORD") {
            for (int k = r.begin; k < r.end; ++k) {
                if (tags[k].c == 2) {
                    blockNames.insert(upperTrim(tags[k].value));
                    break;
                }
            }
        }
    }
    QSet<QByteArray> allHandles;
    for (const Rec& r : recs) {
        if (!r.handle.isEmpty()) {
            allHandles.insert(r.handle);
        }
    }
    for (int i = 0; i < n; ++i) {
        const Rec& r = recs[static_cast<size_t>(i)];
        if (r.section == "OBJECTS" && (r.type == "SORTENTSTABLE" || r.type == "EVALUATION_GRAPH")) {
            removed[static_cast<size_t>(i)] = true;
        }
        if (r.type == "INSERT") {
            for (int k = r.begin; k < r.end; ++k) {
                if (tags[k].c == 2) {
                    if (!blockNames.contains(upperTrim(tags[k].value))) {
                        removed[static_cast<size_t>(i)] = true;
                    }
                    break;
                }
            }
        }
        if (r.type == "PDFUNDERLAY" || r.type == "DWFUNDERLAY" || r.type == "DGNUNDERLAY" ||
            r.type == "IMAGE" || r.type == "WIPEOUT") {
            // La definizione (340) deve esistere.
            for (int k = r.begin; k < r.end; ++k) {
                if (tags[k].c == 340) {
                    if (!allHandles.contains(upperTrim(tags[k].value)) && r.type != "WIPEOUT") {
                        removed[static_cast<size_t>(i)] = true;
                    }
                    break;
                }
            }
        }
    }
    // Attributi e SEQEND di un inserto tolto.
    for (int i = 0; i < n; ++i) {
        if (removed[static_cast<size_t>(i)] && recs[static_cast<size_t>(i)].type == "INSERT") {
            for (int j = i + 1; j < n && (recs[static_cast<size_t>(j)].type == "ATTRIB" ||
                                          recs[static_cast<size_t>(j)].type == "SEQEND"); ++j) {
                removed[static_cast<size_t>(j)] = true;
            }
        }
    }
    // Oggetti il cui proprietario non c'e' piu' (ripetuto finche' cambia).
    bool changed = true;
    while (changed) {
        changed = false;
        QSet<QByteArray> live;
        for (int i = 0; i < n; ++i) {
            if (!removed[static_cast<size_t>(i)] && !recs[static_cast<size_t>(i)].handle.isEmpty()) {
                live.insert(recs[static_cast<size_t>(i)].handle);
            }
        }
        for (int i = 0; i < n; ++i) {
            const Rec& r = recs[static_cast<size_t>(i)];
            if (removed[static_cast<size_t>(i)] || r.section != "OBJECTS") continue;
            if (!r.owner.isEmpty() && r.owner != "0" && !live.contains(r.owner)) {
                removed[static_cast<size_t>(i)] = true;
                changed = true;
            }
        }
    }
    QSet<QByteArray> live;
    for (int i = 0; i < n; ++i) {
        if (!removed[static_cast<size_t>(i)] && !recs[static_cast<size_t>(i)].handle.isEmpty()) {
            live.insert(recs[static_cast<size_t>(i)].handle);
        }
    }
    // Proprietario delle entita' dentro ciascun BLOCK (il suo BLOCK_RECORD) e
    // dello spazio modello, per riparare i 330 che puntano a handle inesistenti.
    QByteArray modelRecord;
    for (const Rec& r : recs) {
        if (r.type == "BLOCK_RECORD") {
            for (int k = r.begin; k < r.end; ++k) {
                if (tags[k].c == 2) {
                    if (upperTrim(tags[k].value) == "*MODEL_SPACE") modelRecord = r.handle;
                    break;
                }
            }
        }
    }
    int removedCount = 0;
    QByteArray currentBlockOwner;
    QByteArray out;
    out.reserve(data.size());
    const auto put = [&out](const Tag& t) {
        out.append(t.code);
        out.append('\n');
        out.append(t.value);
        out.append('\n');
    };
    for (int i = 0; i < n; ++i) {
        const Rec& r = recs[static_cast<size_t>(i)];
        if (removed[static_cast<size_t>(i)]) {
            ++removedCount;
            continue;
        }
        if (r.type == "BLOCK") {
            currentBlockOwner = r.owner;
        } else if (r.type == "ENDBLK") {
            currentBlockOwner.clear();
        }
        const bool isEntitySection = r.section == "ENTITIES" || r.section == "BLOCKS";
        const QByteArray fallbackOwner = r.section == "BLOCKS" ? currentBlockOwner : modelRecord;
        const bool isDict = r.type.startsWith("DICTIONARY") || r.type == "ACDBDICTIONARYWDFLT";
        std::vector<Tag> rec(tags.begin() + r.begin, tags.begin() + r.end);
        std::vector<Tag> kept;
        kept.reserve(rec.size());
        bool inGroup102 = false;
        for (size_t k = 0; k < rec.size(); ++k) {
            const Tag& t = rec[k];
            if (t.c == 102) {
                inGroup102 = t.value.trimmed().startsWith('{');
            }
            if (inGroup102 && t.c == 330 && !live.contains(upperTrim(t.value))) {
                continue; // reattore che non esiste piu'
            }
            if (isDict && t.c == 3 && k + 1 < rec.size() && (rec[k + 1].c == 350 || rec[k + 1].c == 360) &&
                !live.contains(upperTrim(rec[k + 1].value))) {
                ++k;
                continue;
            }
            if (t.c == 360 && !live.contains(upperTrim(t.value))) {
                continue;
            }
            // Riferimenti deboli a oggetti che non esistono (viewport attivo di
            // un layout, stile di visualizzazione...): AutoCAD non li tollera.
            if (r.section != "HEADER" && t.c >= 331 && t.c <= 349 && t.c != 340 &&
                !live.contains(upperTrim(t.value)) && upperTrim(t.value) != "0") {
                continue;
            }
            if (t.c == 330 && isEntitySection && r.type != "BLOCK" && r.type != "ENDBLK" &&
                !fallbackOwner.isEmpty() && !live.contains(upperTrim(t.value))) {
                Tag fixed = t;
                fixed.value = fallbackOwner;
                kept.push_back(fixed);
                continue;
            }
            kept.push_back(t);
        }
        std::vector<Tag> cleaned;
        cleaned.reserve(kept.size());
        for (size_t k = 0; k < kept.size(); ++k) {
            if (kept[k].c == 102 && kept[k].value.trimmed() == "{ACAD_XDICTIONARY" && k + 1 < kept.size() &&
                kept[k + 1].c == 102 && kept[k + 1].value.trimmed() == "}") {
                ++k;
                continue;
            }
            cleaned.push_back(kept[k]);
        }
        if (r.type == "SPLINE") {
            for (size_t k = 0; k + 2 < cleaned.size(); ++k) {
                if (cleaned[k].c == 210 && cleaned[k + 1].c == 220 && cleaned[k + 2].c == 230) {
                    const double x = cleaned[k].value.trimmed().toDouble();
                    const double y = cleaned[k + 1].value.trimmed().toDouble();
                    const double z = cleaned[k + 2].value.trimmed().toDouble();
                    if (std::fabs(x) + std::fabs(y) + std::fabs(z) < 1e-12) {
                        cleaned[k + 2].value = "1.0";
                    }
                    break;
                }
            }
        }
        for (const Tag& t : cleaned) {
            put(t);
        }
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return -1;
    }
    f.write(out);
    if (!f.commit()) {
        return -1;
    }
    return removedCount;
}

}
