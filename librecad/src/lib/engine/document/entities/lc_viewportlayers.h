/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Layer congelati in una finestra di layout e XRIF visibili al suo interno.
** Come in AutoCAD un XRIF si nasconde congelando i suoi layer "XRIF|layer".
**
****************************************************************************/
#ifndef LC_VIEWPORTLAYERS_H
#define LC_VIEWPORTLAYERS_H

#include <QStringList>

#include "lc_viewportentity.h"
#include "rs_block.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_layerlist.h"

namespace lc_acad {
inline bool frozenIn(const LC_ViewportEntity& v, const QString& layer) { return v.frozenLayers().contains(layer, Qt::CaseInsensitive); }

inline void freezeIn(LC_ViewportEntity& v, const QStringList& layers, const bool on) {
    QStringList& frozen = v.frozenLayers();
    for (const QString& name : layers) {
        if (on != frozen.contains(name, Qt::CaseInsensitive)) {
            if (on) frozen << name;
            else frozen.removeIf([&name](const QString& f) { return f.compare(name, Qt::CaseInsensitive) == 0; });
        }
    }
}

/** Riferimenti esterni del disegno, in ordine di nome. */
inline QStringList xrefNames(RS_Graphic& graphic) {
    QStringList names;
    for (unsigned i = 0; i < graphic.countBlocks(); ++i) {
        const RS_Block* b = graphic.blockAt(i);
        if (b != nullptr && b->isXref() && !b->isDeleted()) names << b->getName();
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

inline QStringList xrefLayers(RS_Graphic& graphic, const QString& xref) {
    QStringList names;
    if (const RS_LayerList* layers = graphic.getLayerList()) {
        for (const RS_Layer* l : *layers) {
            if (l != nullptr && l->getName().startsWith(xref + QLatin1Char('|'), Qt::CaseInsensitive)) names << l->getName();
        }
    }
    return names;
}

/** 0 = nascosto, 1 = solo in parte, 2 = tutto visibile. */
inline int xrefShown(RS_Graphic& graphic, const LC_ViewportEntity& v, const QString& xref) {
    const QStringList layers = xrefLayers(graphic, xref);
    int cold = 0;
    for (const QString& name : layers) cold += frozenIn(v, name) ? 1 : 0;
    return cold == 0 ? 2 : cold == layers.size() ? 0 : 1;
}
}

#endif // LC_VIEWPORTLAYERS_H
