/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#ifndef LC_VIEWPORTENTITY_H
#define LC_VIEWPORTENTITY_H

#include <QStringList>

#include "lc_paperspace.h"
#include "rs_entitycontainer.h"

namespace lc_acad {
// In coda alle enumerazioni di rs.h (EntityType ha un tipo intero dichiarato, ActionType ha posto).
constexpr auto EntityPaperViewport = static_cast<RS2::EntityType>(RS2::EntityDimArrowBlock + 1);
constexpr auto ActionDrawPaperViewport = static_cast<RS2::ActionType>(RS2::ActionLast + 1);
}

/** Finestra di layout come oggetto del foglio: si seleziona, si sposta, si cancella, si annulla. */
class LC_ViewportEntity : public RS_EntityContainer {
public:
    LC_ViewportEntity(RS_EntityContainer* parent, const LC_PaperViewport& data);
    LC_ViewportEntity(const LC_ViewportEntity& other) = default;
    RS_Entity* clone() const override;
    RS2::EntityType rtti() const override { return lc_acad::EntityPaperViewport; }

    const LC_PaperViewport& data() const { return m_data; }
    /** Cambia i dati e ridisegna il contorno. */
    void setData(const LC_PaperViewport& data);
    QStringList& frozenLayers() { return m_frozenLayers; }
    const QStringList& frozenLayers() const { return m_frozenLayers; }

    bool isLocked() const { return m_locked; }
    void setLocked(const bool on) { m_locked = on; }
    /** Finestra attiva: rotella e trascinamento agiscono sulla vista al suo interno. */
    bool isActive() const { return m_active; }
    void setActive(const bool on) { m_active = on; }
    /** Millimetri sul foglio per unita' del modello; la vista resta centrata. */
    void setScale(double scale);
    /** Nome scelto per la scala: due voci dell'elenco possono avere lo stesso rapporto. */
    const QString& scaleHint() const { return m_scaleHint; }
    void setScaleHint(const QString& name) { m_scaleHint = name; }
    /** Punto del foglio -> punto della vista (DCS). */
    RS_Vector toView(const RS_Vector& paper) const;
    void zoomAt(const RS_Vector& paper, double ratio);
    void pan(const RS_Vector& paperOffset);
    /** Inquadra un'area del modello. */
    void fit(const RS_Vector& lo, const RS_Vector& hi);

    void update() override;
    void draw(RS_Painter* painter) override;
    RS_VectorSolutions getRefPoints() const override;
    void move(const RS_Vector& offset) override;
    void rotate(const RS_Vector& center, double angle) override;
    void rotate(const RS_Vector& center, const RS_Vector& angleVector) override;
    void scale(const RS_Vector& center, const RS_Vector& factor) override;
    void mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) override;
    void moveRef(const RS_Vector& ref, const RS_Vector& offset) override;
    void stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) override;

protected:
    // I grip sono della finestra, non delle quattro linee del contorno.
    RS_Vector doGetNearestRef(const RS_Vector& coord, double* dist) const override {
        return RS_Entity::doGetNearestRef(coord, dist);
    }
    RS_Vector doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const override {
        return RS_Entity::doGetNearestSelectedRef(coord, dist);
    }

private:
    LC_PaperViewport m_data;
    QStringList m_frozenLayers;
    QString m_scaleHint;
    bool m_locked = false;
    bool m_active = false;
    /** Nuovo rettangolo a scala invariata: il modello resta fermo sul foglio. */
    void setFrame(const RS_Vector& a, const RS_Vector& b);
};

#endif // LC_VIEWPORTENTITY_H
