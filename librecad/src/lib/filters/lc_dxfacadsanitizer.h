/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Ultimo passaggio sul DXF appena scritto: toglie quello che fa rifiutare o
** chiudere AutoCAD (oggetti senza proprietario, inserti di blocchi che non
** esistono, sottofondi senza definizione, ordine di visualizzazione e grafici
** dei blocchi dinamici copiati senza i loro riferimenti, spline con normale
** nulla).
**
****************************************************************************/
#ifndef LC_DXFACADSANITIZER_H
#define LC_DXFACADSANITIZER_H

#include <QString>

namespace lc_dxf {
/** Ritorna il numero di record tolti, -1 in caso di errore di lettura/scrittura. */
int sanitizeForAutoCAD(const QString& path);
}

#endif
