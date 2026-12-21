/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Riempimento pieno di una lettera TrueType. E' un RS_Solid (per le funzioni
** che conoscono gia' i solidi) che porta con se' i contorni veri della lettera
** e li disegna pieni con la regola pari/dispari.
**
****************************************************************************/
#ifndef LC_GLYPHFILL_H
#define LC_GLYPHFILL_H

#include <vector>

#include "rs_solid.h"

class LC_GlyphFill : public RS_Solid {
public:
    LC_GlyphFill(RS_EntityContainer* parent, std::vector<std::vector<RS_Vector>> contours);

    RS_Entity* clone() const override;
    void move(const RS_Vector& offset) override;
    void rotate(const RS_Vector& center, double angle) override;
    void rotate(const RS_Vector& center, const RS_Vector& angleVector) override;
    void scale(const RS_Vector& center, const RS_Vector& factor) override;
    void mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) override;
    void draw(RS_Painter* painter) override;
    void calculateBorders() override;

private:
    void syncCorners();
    std::vector<std::vector<RS_Vector>> m_contours;
};

#endif
