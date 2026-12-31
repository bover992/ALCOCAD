/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#ifndef LC_PATLIBRARY_H
#define LC_PATLIBRARY_H

#include <map>
#include <vector>

#include <QString>
#include <QStringList>

#include "rs_vector.h"

/**
 * Una famiglia di linee parallele di un motivo di tratteggio, come nei file .pat e nei DWG.
 * base e offset sono nel piano del motivo (non lungo la linea, a differenza del .pat).
 */
struct LC_HatchFamily {
    double angle = 0.0;            ///< direzione delle linee, radianti
    RS_Vector base{0.0, 0.0};      ///< un punto della prima linea; qui comincia il tratto
    RS_Vector offset{0.0, 0.0};    ///< da una linea alla successiva
    std::vector<double> dashes;    ///< positivo tratto, negativo vuoto, zero punto; vuoto = continua

    /** Ruotata di angle attorno all'origine e scalata. */
    LC_HatchFamily placed(double turn, double scale) const;
};
using LC_HatchFamilies = std::vector<LC_HatchFamily>;

/** Motivi letti dai file .pat: quelli di ALCOCAD e, se c'e' AutoCAD sul PC, anche i suoi. */
class LC_PatLibrary {
public:
    static const LC_PatLibrary& instance();
    /** Famiglie del motivo, in scala 1 e angolo 0; vuote se il motivo non c'e'. */
    const LC_HatchFamilies& families(const QString& name) const;
    QStringList names() const;
    static std::map<QString, LC_HatchFamilies> parse(const QString& text);
private:
    LC_PatLibrary();
    std::map<QString, LC_HatchFamilies> m_patterns;
};

#endif // LC_PATLIBRARY_H
