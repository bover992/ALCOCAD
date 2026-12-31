/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#ifndef LC_REGIONFINDER_H
#define LC_REGIONFINDER_H

#include <vector>

#include "rs_vector.h"

class RS_Entity;
class RS_EntityContainer;

/**
 * Trova l'area chiusa attorno a un punto, come "Selezionare punto interno" di AutoCAD:
 * spezza gli oggetti nei loro incroci e segue i contorni delle facce che ne nascono.
 */
class LC_RegionFinder {
public:
    struct Piece {
        RS_Vector a{0., 0.}, b{0., 0.};
        bool arc = false;
        RS_Vector center{0., 0.};
        double radius = 0.0, from = 0.0, sweep = 0.0;  // sweep < 0 = orario
        RS_Vector at(double f) const;
        Piece sub(double f0, double f1) const;
        Piece reversed() const;
        double length() const;
    };
    using Loop = std::vector<Piece>;
    /** Il primo contorno e' quello esterno, gli altri le isole. */
    using Region = std::vector<Loop>;

    /** tolerance: distanza sotto la quale due estremi coincidono. */
    explicit LC_RegionFinder(double tolerance) : m_tol(tolerance) {}
    /** Aggiunge gli oggetti visibili che toccano il riquadro (non valido = tutti). */
    void add(const RS_Entity* entity, const RS_Vector& lo, const RS_Vector& hi);
    void addTree(const RS_EntityContainer& container, const RS_Vector& lo, const RS_Vector& hi);
    void build();

    /** Indice della faccia attorno al punto, -1 se il punto non e' in un'area chiusa. */
    int faceAt(const RS_Vector& point) const;
    Region region(int face, const RS_Vector& point) const;
    /** Contorni esterni di tutti i gruppi di oggetti (per "Seleziona oggetti"). */
    std::vector<Region> outlines() const;
    size_t size() const { return m_input.size(); }

    static RS_Entity* entityOf(const Piece& piece);
    static double area(const Loop& loop);
    static bool contains(const std::vector<RS_Vector>& polygon, const RS_Vector& p);
    static std::vector<RS_Vector> polygonOf(const Loop& loop);

private:
    struct Edge {
        Piece piece;
        int a = -1, b = -1;
    };
    struct Face {
        std::vector<int> halves;
        double area = 0.0;
        std::vector<RS_Vector> polygon;
        RS_Vector lo{0., 0.}, hi{0., 0.};
        int component = -1;
    };
    double m_tol;
    std::vector<Piece> m_input;
    std::vector<std::vector<RS_Vector>> m_texts;  // riquadri dei testi: isole
    std::vector<Edge> m_edges;
    std::vector<int> m_next;   // semilato successivo lungo la faccia (2*i avanti, 2*i+1 indietro)
    std::vector<int> m_faceOf;
    std::vector<Face> m_faces;

    void push(const Piece& piece);
    Piece half(int h) const { return (h & 1) != 0 ? m_edges[h / 2].piece.reversed() : m_edges[h / 2].piece; }
    std::vector<Loop> cleanLoops(int face) const;
};

#endif // LC_REGIONFINDER_H
