/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Finestre di scelta di AutoCAD: colore, tipo di linea, spessore di linea.
**
****************************************************************************/
#ifndef LC_ACADPICKERS_H
#define LC_ACADPICKERS_H

#include <QList>
#include <QString>

#include "rs.h"
#include "rs_color.h"
#include "rs_pen.h"

class LC_LineTypeList;
class QWidget;

namespace lc_acad {
/** "Seleziona colore": indice dei colori e True Color. Falso se si annulla. */
bool pickColor(QWidget* parent, RS_Color& color, bool allowByLayer);
/** Nome come in AutoCAD: rosso, giallo..., numero dell'indice o r,g,b. */
QString colorName(const RS_Color& color);
/** Legge "rosso", "30" o "10,20,30". */
bool parseColor(const QString& text, RS_Color& color);
/** "Seleziona tipo di linea": scrive il tipo scelto nella penna. */
bool pickLineType(QWidget* parent, const LC_LineTypeList* list, RS_Pen& pen);
/** "Spessore di linea". */
bool pickLineWidth(QWidget* parent, RS2::LineWidth& width);
QString lineWidthName(RS2::LineWidth width);
QList<RS2::LineWidth> lineWidths();
}

#endif // LC_ACADPICKERS_H
