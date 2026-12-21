/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Spazio carta dei layout: entità del layout (cartigli, squadrature, testi)
** e finestre (VIEWPORT) che mostrano lo spazio modello in scala.
**
****************************************************************************/
#ifndef LC_PAPERSPACE_H
#define LC_PAPERSPACE_H

#include <cstdint>
#include <memory>
#include <vector>

#include <QString>

#include "drw_entities.h"
#include "rs_entitycontainer.h"
#include "rs_vector.h"

/** Una finestra di layout (entità VIEWPORT di AutoCAD). */
struct LC_PaperViewport {
    std::uint32_t handle = 0;
    int id = 0;                 // 1 = finestra dell'intero foglio (non si disegna)
    int status = 0;             // 0 = spenta
    RS_Vector center;           // centro sul foglio (unità carta)
    double width = 0.0;         // larghezza sul foglio
    double height = 0.0;        // altezza sul foglio
    RS_Vector viewCenter;       // centro della vista nel modello
    double viewHeight = 0.0;    // altezza della vista nel modello
    double twistAngle = 0.0;    // rotazione della vista (radianti)
    QString layer;              // layer del contorno della finestra
    std::vector<std::uint32_t> frozenLayerHandles;
    /** Dati originali letti dal file, riscritti invariati al salvataggio. */
    std::shared_ptr<DRW_Viewport> source;

    bool isPaperSheet() const { return id == 1; }
    bool isOn() const { return status != 0 || id == 0; }
    /** Fattore modello -> carta (es. 1:50 -> 0.02). */
    double scale() const { return viewHeight > 1e-12 ? height / viewHeight : 0.0; }
    RS_Vector paperMin() const { return center - RS_Vector(width / 2.0, height / 2.0); }
    RS_Vector paperMax() const { return center + RS_Vector(width / 2.0, height / 2.0); }
};

/** Contenuto dello spazio carta di un layout (blocco *Paper_Space*). */
class LC_PaperSpace {
public:
    explicit LC_PaperSpace(std::uint32_t blockRecordHandle, const QString& blockName)
        : m_blockRecordHandle(blockRecordHandle), m_blockName(blockName),
          m_entities(std::make_unique<RS_EntityContainer>(nullptr, true)) {}

    std::uint32_t blockRecordHandle() const { return m_blockRecordHandle; }
    const QString& blockName() const { return m_blockName; }
    RS_EntityContainer* entities() const { return m_entities.get(); }
    std::vector<LC_PaperViewport>& viewports() { return m_viewports; }
    const std::vector<LC_PaperViewport>& viewports() const { return m_viewports; }

private:
    std::uint32_t m_blockRecordHandle = 0;
    QString m_blockName;
    std::unique_ptr<RS_EntityContainer> m_entities;
    std::vector<LC_PaperViewport> m_viewports;
};

#endif // LC_PAPERSPACE_H
