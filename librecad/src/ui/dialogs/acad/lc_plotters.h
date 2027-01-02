/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Plotter PDF di AutoCAD (.pc3 con il suo .pmp) e i loro formati di foglio.
** I file si leggono soltanto.
**
****************************************************************************/
#ifndef LC_PLOTTERS_H
#define LC_PLOTTERS_H

#include <QList>
#include <QMarginsF>
#include <QSizeF>
#include <QString>

namespace lc_acad {
struct Sheet {
    QString name;       ///< nome canonico, quello salvato nel disegno
    QString label;      ///< nome mostrato
    QSizeF size;        ///< millimetri, com'e' orientato il foglio
};
struct Plotter {
    QString file;       ///< "DWG To PDF_ALCO.pc3"
    QList<Sheet> sheets;
};
/** Plotter PDF con formati propri trovati nelle cartelle di AutoCAD e in @p folder (es. un eTransmit). */
QList<Plotter> pdfPlotters(const QString& folder);
/** "A3 (420 x 297 mm)", "A3 allungato (630 x 297 mm)" o "700 x 400 mm". */
QString sheetName(double width, double height);
/** Nome canonico del formato per il driver "DWG To PDF". */
QString canonicalSheet(double width, double height);
}

#endif // LC_PLOTTERS_H
