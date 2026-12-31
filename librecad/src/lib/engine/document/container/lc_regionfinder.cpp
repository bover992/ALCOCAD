/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_regionfinder.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <unordered_map>

#include "lc_splinepoints.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_mtext.h"

namespace {
double cross(const RS_Vector& a, const RS_Vector& b) { return a.x * b.y - a.y * b.x; }

/** Posizione 0..1 di un punto lungo il tratto; per gli archi secondo l'angolo. */
double fraction(const LC_RegionFinder::Piece& s, const RS_Vector& p) {
    if (!s.arc) {
        const RS_Vector d = s.b - s.a;
        const double l2 = d.dotP(d);
        return l2 > 0.0 ? (p - s.a).dotP(d) / l2 : 0.0;
    }
    double turn = (p - s.center).angle() - s.from;
    if (s.sweep < 0.0) turn = -turn;
    turn = std::fmod(turn, 2.0 * M_PI);
    if (turn < 0.0) turn += 2.0 * M_PI;
    const double sweep = std::abs(s.sweep);
    // Appena prima dell'inizio, non un giro dopo.
    if (turn > sweep + (2.0 * M_PI - sweep) / 2.0) turn -= 2.0 * M_PI;
    return turn / sweep;
}
}

RS_Vector LC_RegionFinder::Piece::at(const double f) const {
    if (f <= 0.0) return a;
    if (f >= 1.0) return b;
    if (!arc) return a + (b - a) * f;
    return center + RS_Vector{from + sweep * f} * radius;
}

LC_RegionFinder::Piece LC_RegionFinder::Piece::sub(const double f0, const double f1) const {
    Piece r = *this;
    r.a = at(f0);
    r.b = at(f1);
    r.from = from + sweep * f0;
    r.sweep = sweep * (f1 - f0);
    return r;
}

LC_RegionFinder::Piece LC_RegionFinder::Piece::reversed() const {
    Piece r = *this;
    std::swap(r.a, r.b);
    r.from = from + sweep;
    r.sweep = -sweep;
    return r;
}

double LC_RegionFinder::Piece::length() const {
    return arc ? std::abs(sweep) * radius : a.distanceTo(b);
}

RS_Entity* LC_RegionFinder::entityOf(const Piece& s) {
    if (!s.arc) return new RS_Line(nullptr, s.a, s.b);
    return new RS_Arc(nullptr, RS_ArcData(s.center, s.radius, RS_Math::correctAngle(s.from),
                                          RS_Math::correctAngle(s.from + s.sweep), s.sweep < 0.0));
}

double LC_RegionFinder::area(const Loop& loop) {
    if (loop.empty()) return 0.0;
    const RS_Vector o = loop.front().a;  // lontano dall'origine si perderebbero cifre
    double sum = 0.0;
    for (const Piece& s : loop) {
        sum += cross(s.a - o, s.b - o);
        if (s.arc) sum += s.radius * s.radius * (s.sweep - std::sin(s.sweep));
    }
    return sum / 2.0;
}

std::vector<RS_Vector> LC_RegionFinder::polygonOf(const Loop& loop) {
    std::vector<RS_Vector> points;
    for (const Piece& s : loop) {
        const int n = s.arc ? std::max(2, static_cast<int>(std::abs(s.sweep) / 0.06)) : 1;
        for (int i = 0; i < n; ++i) points.push_back(s.at(static_cast<double>(i) / n));
    }
    return points;
}

bool LC_RegionFinder::contains(const std::vector<RS_Vector>& polygon, const RS_Vector& p) {
    bool inside = false;
    for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const RS_Vector& a = polygon[i];
        const RS_Vector& b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
    }
    return inside;
}

void LC_RegionFinder::push(const Piece& piece) {
    if (piece.length() <= m_tol) return;
    // Mai piu' di mezzo giro: cosi' nessun tratto si chiude su se stesso.
    const int n = piece.arc ? static_cast<int>(std::ceil(std::abs(piece.sweep) / 3.0)) : 1;
    for (int i = 0; i < n; ++i) m_input.push_back(n == 1 ? piece : piece.sub(static_cast<double>(i) / n, static_cast<double>(i + 1) / n));
}

void LC_RegionFinder::add(const RS_Entity* e, const RS_Vector& lo, const RS_Vector& hi) {
    if (e == nullptr || e->isDeleted() || !e->isVisible() || e->isConstruction()) return;
    const RS2::EntityType type = e->rtti();
    if (type == RS2::EntityHatch || type == RS2::EntityPoint || type == RS2::EntityImage || RS2::isDimensionalEntity(type)) return;
    if (lo.valid && hi.valid) {
        const RS_Vector mn = e->getMin(), mx = e->getMax();
        if (mn.x > hi.x || mn.y > hi.y || mx.x < lo.x || mx.y < lo.y) return;
    }
    switch (type) {
        case RS2::EntityText:
        case RS2::EntityMText: {
            const RS_Vector mn = e->getMin(), mx = e->getMax();
            const double m = (mx.y - mn.y) * 0.2;
            m_texts.push_back({{mn.x - m, mn.y - m}, {mx.x + m, mn.y - m}, {mx.x + m, mx.y + m}, {mn.x - m, mx.y + m}});
            return;
        }
        case RS2::EntityLine:
            push({e->getStartpoint(), e->getEndpoint()});
            return;
        case RS2::EntityCircle: {
            Piece s;
            s.arc = true;
            s.center = e->getCenter();
            s.radius = e->getRadius();
            s.sweep = 2.0 * M_PI;
            s.a = s.b = s.center + RS_Vector{s.radius, 0.0};
            push(s);
            return;
        }
        case RS2::EntityArc: {
            const auto* arc = static_cast<const RS_Arc*>(e);
            Piece s;
            s.arc = true;
            s.center = arc->getCenter();
            s.radius = arc->getRadius();
            s.from = arc->getAngle1();
            s.sweep = arc->isReversed() ? -arc->getAngleLength() : arc->getAngleLength();
            s.a = arc->getStartpoint();
            s.b = arc->getEndpoint();
            push(s);
            return;
        }
        default:
            break;
    }
    std::vector<RS_Vector> points;
    if (type == RS2::EntityEllipse) {
        const auto* el = static_cast<const RS_Ellipse*>(e);
        const bool whole = !el->isEllipticArc();
        const double a1 = whole ? 0.0 : el->isReversed() ? el->getAngle2() : el->getAngle1();
        double a2 = whole ? 2.0 * M_PI : el->isReversed() ? el->getAngle1() : el->getAngle2();
        while (a2 <= a1 + 1.0e-9) a2 += 2.0 * M_PI;
        const int n = std::max(8, static_cast<int>((a2 - a1) / (2.0 * M_PI) * 144.0));
        for (int i = 0; i <= n; ++i) points.push_back(el->getEllipsePoint(a1 + (a2 - a1) * i / n));
        if (whole) points.back() = points.front();
    } else if (type == RS2::EntitySplinePoints) {
        points = static_cast<const LC_SplinePoints*>(e)->getStrokePoints();
    } else if (e->isContainer()) {
        addTree(*static_cast<const RS_EntityContainer*>(e), lo, hi);
        return;
    }
    for (size_t i = 1; i < points.size(); ++i) push({points[i - 1], points[i]});
}

void LC_RegionFinder::addTree(const RS_EntityContainer& container, const RS_Vector& lo, const RS_Vector& hi) {
    for (const RS_Entity* child : container) add(child, lo, hi);
}

void LC_RegionFinder::build() {
    const size_t n = m_input.size();
    struct Box { double x0, y0, x1, y1; };
    std::vector<Box> boxes(n);
    std::vector<std::vector<double>> cuts(n);
    for (size_t i = 0; i < n; ++i) {
        const Piece& s = m_input[i];
        Box b{std::min(s.a.x, s.b.x), std::min(s.a.y, s.b.y), std::max(s.a.x, s.b.x), std::max(s.a.y, s.b.y)};
        if (s.arc) b = {s.center.x - s.radius, s.center.y - s.radius, s.center.x + s.radius, s.center.y + s.radius};
        boxes[i] = {b.x0 - m_tol, b.y0 - m_tol, b.x1 + m_tol, b.y1 + m_tol};
    }

    const auto cut = [&](const size_t i, const RS_Vector& p) {
        const Piece& s = m_input[i];
        const double f = fraction(s, p);
        const double eps = m_tol / s.length();
        if (f > eps && f < 1.0 - eps) cuts[i].push_back(f);
    };
    const auto onPiece = [&](const Piece& s, const RS_Vector& p) {
        const double f = fraction(s, p), eps = m_tol / s.length();
        if (f < -eps || f > 1.0 + eps) return false;
        return s.arc ? std::abs(p.distanceTo(s.center) - s.radius) <= m_tol
                     : std::abs(cross(s.b - s.a, p - s.a)) <= m_tol * s.length();
    };
    const auto meet = [&](const size_t i, const size_t j) {
        const Piece& s = m_input[i];
        const Piece& t = m_input[j];
        // Un estremo che cade sull'altro tratto lo spezza: vale anche per i tratti sovrapposti.
        for (const RS_Vector& p : {t.a, t.b}) if (onPiece(s, p)) cut(i, p);
        for (const RS_Vector& p : {s.a, s.b}) if (onPiece(t, p)) cut(j, p);
        RS_Vector hits[2];
        int count = 0;
        if (!s.arc && !t.arc) {
            const RS_Vector d = s.b - s.a, e = t.b - t.a;
            const double den = cross(d, e);
            if (std::abs(den) < 1.0e-12 * d.magnitude() * e.magnitude()) return;
            hits[count++] = s.a + d * (cross(t.a - s.a, e) / den);
        } else if (s.arc && t.arc) {
            const RS_Vector d = t.center - s.center;
            const double l = d.magnitude();
            if (l < m_tol) return;
            const double x = (l * l + s.radius * s.radius - t.radius * t.radius) / (2.0 * l);
            double h2 = s.radius * s.radius - x * x;
            if (h2 < -2.0 * s.radius * m_tol) return;
            h2 = std::sqrt(std::max(0.0, h2));
            const RS_Vector u = d * (1.0 / l), w{-u.y, u.x};
            hits[count++] = s.center + u * x + w * h2;
            hits[count++] = s.center + u * x - w * h2;
        } else {
            const Piece& line = s.arc ? t : s;
            const Piece& arc = s.arc ? s : t;
            const RS_Vector u = (line.b - line.a) * (1.0 / line.length());
            const double x = (arc.center - line.a).dotP(u);
            const RS_Vector foot = line.a + u * x;
            const double d2 = (arc.center - foot).squared();
            double h2 = arc.radius * arc.radius - d2;
            if (h2 < -2.0 * arc.radius * m_tol) return;
            h2 = std::sqrt(std::max(0.0, h2));
            hits[count++] = foot + u * h2;
            hits[count++] = foot - u * h2;
        }
        for (int k = 0; k < count; ++k) {
            const double fs = fraction(s, hits[k]), ft = fraction(t, hits[k]);
            const double es = m_tol / s.length(), et = m_tol / t.length();
            if (fs < -es || fs > 1.0 + es || ft < -et || ft > 1.0 + et) continue;
            cut(i, hits[k]);
            cut(j, hits[k]);
        }
    };
    std::vector<size_t> order(n);
    std::iota(order.begin(), order.end(), size_t{0});
    std::sort(order.begin(), order.end(), [&](const size_t a, const size_t b) { return boxes[a].x0 < boxes[b].x0; });
    std::vector<size_t> active;
    for (const size_t i : order) {
        const Box& b = boxes[i];
        size_t kept = 0;
        for (const size_t j : active) {
            if (boxes[j].x1 < b.x0) continue;
            active[kept++] = j;
            if (boxes[j].y0 <= b.y1 && boxes[j].y1 >= b.y0) meet(j, i);
        }
        active.resize(kept);
        active.push_back(i);
    }

    // Vertici: estremi piu' vicini della tolleranza sono lo stesso punto.
    std::vector<RS_Vector> vertices;
    std::unordered_map<unsigned long long, std::vector<int>> grid;
    const double cell = m_tol * 2.0;
    const auto key = [](const long long x, const long long y) {
        return static_cast<unsigned long long>(x) * 0x9E3779B97F4A7C15ULL ^ static_cast<unsigned long long>(y);
    };
    const auto vertex = [&](const RS_Vector& p) {
        const auto x = static_cast<long long>(std::floor(p.x / cell)), y = static_cast<long long>(std::floor(p.y / cell));
        for (long long dx = -1; dx <= 1; ++dx) {
            for (long long dy = -1; dy <= 1; ++dy) {
                const auto it = grid.find(key(x + dx, y + dy));
                if (it == grid.end()) continue;
                for (const int v : it->second) if (vertices[v].distanceTo(p) <= m_tol * 1.5) return v;
            }
        }
        vertices.push_back(p);
        grid[key(x, y)].push_back(static_cast<int>(vertices.size()) - 1);
        return static_cast<int>(vertices.size()) - 1;
    };
    std::map<std::pair<int, int>, std::vector<RS_Vector>> seen;  // tratti sovrapposti: uno solo
    for (size_t i = 0; i < n; ++i) {
        std::vector<double>& c = cuts[i];
        c.push_back(0.0);
        c.push_back(1.0);
        std::sort(c.begin(), c.end());
        for (size_t k = 1; k < c.size(); ++k) {
            if ((c[k] - c[k - 1]) * m_input[i].length() <= m_tol) continue;
            Edge e;
            e.piece = m_input[i].sub(c[k - 1], c[k]);
            e.a = vertex(e.piece.a);
            e.b = vertex(e.piece.b);
            if (e.a == e.b) continue;
            const RS_Vector middle = e.piece.at(0.5);
            auto& same = seen[std::minmax(e.a, e.b)];
            if (std::any_of(same.begin(), same.end(), [&](const RS_Vector& m) { return m.distanceTo(middle) <= m_tol * 4.0; })) continue;
            same.push_back(middle);
            m_edges.push_back(e);
        }
    }

    // Via i rami che non chiudono nulla.
    std::vector<int> degree(vertices.size(), 0);
    std::vector<std::vector<int>> at(vertices.size());
    for (size_t i = 0; i < m_edges.size(); ++i) {
        for (const int v : {m_edges[i].a, m_edges[i].b}) {
            ++degree[v];
            at[v].push_back(static_cast<int>(i));
        }
    }
    std::vector<char> dead(m_edges.size(), 0);
    std::vector<int> loose;
    for (size_t v = 0; v < degree.size(); ++v) if (degree[v] == 1) loose.push_back(static_cast<int>(v));
    while (!loose.empty()) {
        const int v = loose.back();
        loose.pop_back();
        for (const int i : at[v]) {
            if (dead[i] != 0) continue;
            dead[i] = 1;
            for (const int w : {m_edges[i].a, m_edges[i].b}) if (--degree[w] == 1) loose.push_back(w);
        }
    }

    // Attorno a ogni vertice i semilati uscenti in ordine di angolo; dal verso contrario si
    // prende il precedente: la faccia resta sempre a sinistra.
    m_next.assign(m_edges.size() * 2, -1);
    for (size_t v = 0; v < at.size(); ++v) {
        double reach = RS_MAXDOUBLE;
        for (const int i : at[v]) if (dead[i] == 0) reach = std::min(reach, m_edges[i].piece.length());
        std::vector<std::pair<double, int>> out;
        for (const int i : at[v]) {
            if (dead[i] != 0) continue;
            const int h = m_edges[i].a == static_cast<int>(v) ? 2 * i : 2 * i + 1;
            const Piece s = half(h);
            // Poco avanti lungo il tratto: distingue anche archi e linee tangenti fra loro.
            out.emplace_back((s.at(std::min(0.5, 0.2 * reach / s.length())) - s.a).angle(), h);
        }
        std::sort(out.begin(), out.end());
        for (size_t k = 0; k < out.size(); ++k) {
            const int before = out[(k + out.size() - 1) % out.size()].second;
            m_next[out[k].second ^ 1] = before;
        }
    }

    std::vector<int> parent(vertices.size());
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&](int v) {
        while (parent[v] != v) v = parent[v] = parent[parent[v]];
        return v;
    };
    for (size_t i = 0; i < m_edges.size(); ++i) if (dead[i] == 0) parent[root(m_edges[i].a)] = root(m_edges[i].b);

    m_faceOf.assign(m_next.size(), -1);
    for (int h = 0; h < static_cast<int>(m_next.size()); ++h) {
        if (m_next[h] < 0 || m_faceOf[h] >= 0 || dead[h / 2] != 0) continue;
        Face face;
        Loop loop;
        for (int k = h; k >= 0 && m_faceOf[k] < 0; k = m_next[k]) {
            m_faceOf[k] = static_cast<int>(m_faces.size());
            face.halves.push_back(k);
            loop.push_back(half(k));
        }
        face.area = area(loop);
        face.polygon = polygonOf(loop);
        face.component = root(m_edges[h / 2].a);
        face.lo = face.hi = loop.front().a;
        for (const RS_Vector& p : face.polygon) {
            face.lo = RS_Vector::minimum(face.lo, p);
            face.hi = RS_Vector::maximum(face.hi, p);
        }
        m_faces.push_back(std::move(face));
    }
}

int LC_RegionFinder::faceAt(const RS_Vector& p) const {
    int best = -1;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const Face& f = m_faces[i];
        if (f.area <= m_tol * m_tol || p.x < f.lo.x || p.y < f.lo.y || p.x > f.hi.x || p.y > f.hi.y) continue;
        if (best >= 0 && m_faces[best].area <= f.area) continue;
        if (contains(f.polygon, p)) best = static_cast<int>(i);
    }
    return best;
}

std::vector<LC_RegionFinder::Loop> LC_RegionFinder::cleanLoops(const int face) const {
    // Un lato percorso nei due versi unisce due contorni ma non separa niente: si toglie.
    const auto bridge = [&](const int h) { return m_faceOf[h ^ 1] == face; };
    std::vector<Loop> loops;
    std::vector<int> done;
    std::vector<int> halves = m_faces[face].halves;
    std::sort(halves.begin(), halves.end());
    std::vector<char> used(halves.size(), 0);
    const auto position = [&](const int h) { return std::lower_bound(halves.begin(), halves.end(), h) - halves.begin(); };
    for (const int start : halves) {
        if (used[position(start)] != 0 || bridge(start)) continue;
        Loop loop;
        int h = start;
        do {
            used[position(h)] = 1;
            loop.push_back(half(h));
            h = m_next[h];
            for (int guard = 0; bridge(h) && guard < 100000; ++guard) h = m_next[h ^ 1];
        } while (h != start && used[position(h)] == 0);
        loops.push_back(std::move(loop));
    }
    std::sort(loops.begin(), loops.end(), [](const Loop& a, const Loop& b) { return area(a) > area(b); });
    return loops;
}

LC_RegionFinder::Region LC_RegionFinder::region(const int face, const RS_Vector& point) const {
    Region result = cleanLoops(face);
    if (result.empty()) return result;
    std::vector<std::vector<RS_Vector>> polygons;
    for (const Loop& loop : result) polygons.push_back(polygonOf(loop));
    const auto inside = [&](const RS_Vector& p) {
        if (!contains(polygons.front(), p)) return false;
        for (size_t i = 1; i < polygons.size(); ++i) if (contains(polygons[i], p)) return false;
        return true;
    };
    // Isole: i gruppi di oggetti staccati dal contorno, dal piu' grande; quelli dentro a un'isola no.
    const Face& f = m_faces[face];
    std::vector<int> outer;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        const Face& g = m_faces[i];
        if (g.area < 0.0 && g.component != f.component && g.lo.x >= f.lo.x && g.lo.y >= f.lo.y && g.hi.x <= f.hi.x && g.hi.y <= f.hi.y) {
            outer.push_back(static_cast<int>(i));
        }
    }
    std::sort(outer.begin(), outer.end(), [&](const int a, const int b) { return m_faces[a].area < m_faces[b].area; });
    for (const int i : outer) {
        if (!inside(half(m_faces[i].halves.front()).a)) continue;
        for (Loop& loop : cleanLoops(i)) {
            polygons.push_back(polygonOf(loop));
            result.push_back(std::move(loop));
        }
    }
    for (const std::vector<RS_Vector>& box : m_texts) {
        if (contains(box, point) || !std::all_of(box.begin(), box.end(), inside)) continue;
        Loop loop;
        for (size_t i = 0; i < box.size(); ++i) loop.push_back({box[i], box[(i + 1) % box.size()]});
        polygons.push_back(box);
        result.push_back(std::move(loop));
    }
    return result;
}

std::vector<LC_RegionFinder::Region> LC_RegionFinder::outlines() const {
    std::vector<Region> result;
    for (size_t i = 0; i < m_faces.size(); ++i) {
        if (m_faces[i].area >= 0.0) continue;
        Region region = cleanLoops(static_cast<int>(i));
        if (!region.empty()) result.push_back(std::move(region));
    }
    return result;
}
