#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace geom {

constexpr double EPS = 1e-6;
constexpr double KERF_GAP = 1.0;
constexpr double MIN_CLEARANCE = KERF_GAP - EPS;
constexpr double ZERO_DIST2_TOL = 1e-24;
constexpr double PI = 3.141592653589793238462643383279502884;

struct Pt {
    double x = 0.0;
    double y = 0.0;
};

struct Edge {
    double x1, y1, x2, y2;
    double dx, dy, len2;
    double min_x, min_y, max_x, max_y;
};

inline double signed_area(const std::vector<Pt>& verts) {
    const size_t n = verts.size();
    if (n < 3) return 0.0;
    double total = 0.0;
    double x1 = verts[n - 1].x;
    double y1 = verts[n - 1].y;
    for (const auto& p : verts) {
        total += x1 * p.y - p.x * y1;
        x1 = p.x;
        y1 = p.y;
    }
    return 0.5 * total;
}

inline void build_edges(
    const std::vector<Pt>& verts,
    std::vector<Edge>& edges,
    double& min_x,
    double& min_y,
    double& max_x,
    double& max_y
) {
    edges.clear();
    edges.reserve(verts.size());
    min_x = std::numeric_limits<double>::infinity();
    min_y = std::numeric_limits<double>::infinity();
    max_x = -std::numeric_limits<double>::infinity();
    max_y = -std::numeric_limits<double>::infinity();
    if (verts.empty()) return;

    double x1 = verts.back().x;
    double y1 = verts.back().y;
    for (const auto& p : verts) {
        double x2 = p.x;
        double y2 = p.y;
        if (x2 < min_x) min_x = x2;
        if (x2 > max_x) max_x = x2;
        if (y2 < min_y) min_y = y2;
        if (y2 > max_y) max_y = y2;
        double dx = x2 - x1;
        double dy = y2 - y1;
        double len2 = dx * dx + dy * dy;
        edges.push_back(Edge{
            x1, y1, x2, y2, dx, dy, len2,
            std::min(x1, x2), std::min(y1, y2),
            std::max(x1, x2), std::max(y1, y2)
        });
        x1 = x2;
        y1 = y2;
    }
}

inline std::tuple<double, double, double> point_to_segment_dist2(
    double px, double py,
    double ax, double ay,
    double bx, double by,
    double dx, double dy,
    double len2
) {
    double cx, cy;
    if (len2 <= 0.0) {
        cx = ax;
        cy = ay;
    } else {
        double t = ((px - ax) * dx + (py - ay) * dy) / len2;
        if (t <= 0.0) {
            cx = ax;
            cy = ay;
        } else if (t >= 1.0) {
            cx = bx;
            cy = by;
        } else {
            cx = ax + t * dx;
            cy = ay + t * dy;
        }
    }
    double ex = px - cx;
    double ey = py - cy;
    return {ex * ex + ey * ey, cx, cy};
}

inline bool point_in_polygon(double px, double py, const std::vector<Pt>& verts) {
    bool inside = false;
    const size_t n = verts.size();
    if (n < 3) return false;
    double x1 = verts[n - 1].x;
    double y1 = verts[n - 1].y;
    for (const auto& p : verts) {
        double x2 = p.x;
        double y2 = p.y;
        if ((y1 > py) != (y2 > py)) {
            double x_int = x1 + (py - y1) * (x2 - x1) / (y2 - y1);
            if (px < x_int) inside = !inside;
        }
        x1 = x2;
        y1 = y2;
    }
    return inside;
}

struct FittedPiece {
    int placement_idx = 0;
    int64_t set_id = 0;
    std::string piece_id;
    bool is_circle = false;
    double cx = 0.0;
    double cy = 0.0;
    double radius = 0.0;
    std::vector<Pt> vertices;
    std::vector<Edge> edges;
    double min_x = 0.0, min_y = 0.0, max_x = 0.0, max_y = 0.0;
};

inline double aabb_distance2(const FittedPiece& a, const FittedPiece& b) {
    double dx = b.min_x - a.max_x;
    if (dx < 0.0) {
        dx = a.min_x - b.max_x;
        if (dx < 0.0) dx = 0.0;
    }
    double dy = b.min_y - a.max_y;
    if (dy < 0.0) {
        dy = a.min_y - b.max_y;
        if (dy < 0.0) dy = 0.0;
    }
    return dx * dx + dy * dy;
}

inline std::pair<double, Pt> polygon_polygon_distance(const FittedPiece& a, const FittedPiece& b) {
    double best_d2 = std::numeric_limits<double>::infinity();
    Pt best_loc{0.5 * (a.min_x + b.min_x), 0.5 * (a.min_y + b.min_y)};

    for (const auto& ea : a.edges) {
        for (const auto& eb : b.edges) {
            double gx = eb.min_x - ea.max_x;
            if (gx < 0.0) {
                gx = ea.min_x - eb.max_x;
                if (gx < 0.0) gx = 0.0;
            }
            double gy = eb.min_y - ea.max_y;
            if (gy < 0.0) {
                gy = ea.min_y - eb.max_y;
                if (gy < 0.0) gy = 0.0;
            }
            double aabb_d2 = gx * gx + gy * gy;
            if (aabb_d2 >= best_d2) continue;

            if (aabb_d2 == 0.0) {
                double o1 = eb.dx * (ea.y1 - eb.y1) - eb.dy * (ea.x1 - eb.x1);
                double o2 = eb.dx * (ea.y2 - eb.y1) - eb.dy * (ea.x2 - eb.x1);
                if ((o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0)) {
                    double o3 = ea.dx * (eb.y1 - ea.y1) - ea.dy * (eb.x1 - ea.x1);
                    double o4 = ea.dx * (eb.y2 - ea.y1) - ea.dy * (eb.x2 - ea.x1);
                    if ((o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0)) {
                        double t = o1 / (o1 - o2);
                        return {0.0, Pt{ea.x1 + t * ea.dx, ea.y1 + t * ea.dy}};
                    }
                }
            }

            auto [d1, w1x, w1y] = point_to_segment_dist2(ea.x1, ea.y1, eb.x1, eb.y1, eb.x2, eb.y2, eb.dx, eb.dy, eb.len2);
            if (d1 < best_d2) {
                best_d2 = d1;
                best_loc = {0.5 * (ea.x1 + w1x), 0.5 * (ea.y1 + w1y)};
                if (best_d2 <= ZERO_DIST2_TOL) return {0.0, best_loc};
            }

            auto [d2, w2x, w2y] = point_to_segment_dist2(ea.x2, ea.y2, eb.x1, eb.y1, eb.x2, eb.y2, eb.dx, eb.dy, eb.len2);
            if (d2 < best_d2) {
                best_d2 = d2;
                best_loc = {0.5 * (ea.x2 + w2x), 0.5 * (ea.y2 + w2y)};
                if (best_d2 <= ZERO_DIST2_TOL) return {0.0, best_loc};
            }

            auto [d3, w3x, w3y] = point_to_segment_dist2(eb.x1, eb.y1, ea.x1, ea.y1, ea.x2, ea.y2, ea.dx, ea.dy, ea.len2);
            if (d3 < best_d2) {
                best_d2 = d3;
                best_loc = {0.5 * (eb.x1 + w3x), 0.5 * (eb.y1 + w3y)};
                if (best_d2 <= ZERO_DIST2_TOL) return {0.0, best_loc};
            }

            auto [d4, w4x, w4y] = point_to_segment_dist2(eb.x2, eb.y2, ea.x1, ea.y1, ea.x2, ea.y2, ea.dx, ea.dy, ea.len2);
            if (d4 < best_d2) {
                best_d2 = d4;
                best_loc = {0.5 * (eb.x2 + w4x), 0.5 * (eb.y2 + w4y)};
                if (best_d2 <= ZERO_DIST2_TOL) return {0.0, best_loc};
            }
        }
    }

    const Pt& a0 = a.vertices[0];
    if (b.min_x <= a0.x && a0.x <= b.max_x && b.min_y <= a0.y && a0.y <= b.max_y) {
        if (point_in_polygon(a0.x, a0.y, b.vertices)) return {0.0, a0};
    }
    const Pt& b0 = b.vertices[0];
    if (a.min_x <= b0.x && b0.x <= a.max_x && a.min_y <= b0.y && b0.y <= a.max_y) {
        if (point_in_polygon(b0.x, b0.y, a.vertices)) return {0.0, b0};
    }

    return {std::sqrt(best_d2), best_loc};
}

inline std::pair<double, Pt> polygon_circle_distance(const FittedPiece& poly, const FittedPiece& circ) {
    const double cx = circ.cx;
    const double cy = circ.cy;
    const double r = circ.radius;

    if (poly.min_x <= cx && cx <= poly.max_x && poly.min_y <= cy && cy <= poly.max_y) {
        if (point_in_polygon(cx, cy, poly.vertices)) return {0.0, Pt{cx, cy}};
    }

    double best_d2 = std::numeric_limits<double>::infinity();
    double best_wx = cx, best_wy = cy;
    for (const auto& e : poly.edges) {
        double gx = (cx < e.min_x) ? (e.min_x - cx) : ((cx > e.max_x) ? (cx - e.max_x) : 0.0);
        double gy = (cy < e.min_y) ? (e.min_y - cy) : ((cy > e.max_y) ? (cy - e.max_y) : 0.0);
        if (gx * gx + gy * gy >= best_d2) continue;
        auto [d2, wx, wy] = point_to_segment_dist2(cx, cy, e.x1, e.y1, e.x2, e.y2, e.dx, e.dy, e.len2);
        if (d2 < best_d2) {
            best_d2 = d2;
            best_wx = wx;
            best_wy = wy;
        }
    }

    double center_dist = std::sqrt(best_d2);
    double gap = center_dist - r;
    if (gap <= 0.0) return {0.0, Pt{best_wx, best_wy}};

    if (center_dist > 0.0) {
        double ux = (best_wx - cx) / center_dist;
        double uy = (best_wy - cy) / center_dist;
        double cbx = cx + ux * r;
        double cby = cy + uy * r;
        return {gap, Pt{0.5 * (cbx + best_wx), 0.5 * (cby + best_wy)}};
    }
    return {gap, Pt{cx, cy}};
}

inline std::pair<double, Pt> circle_circle_distance(const FittedPiece& a, const FittedPiece& b) {
    double dx = b.cx - a.cx;
    double dy = b.cy - a.cy;
    double d = std::hypot(dx, dy);
    double gap = d - (a.radius + b.radius);
    Pt loc{a.cx, a.cy};
    if (d > 0.0) {
        double ux = dx / d;
        double uy = dy / d;
        double p1x = a.cx + ux * a.radius;
        double p1y = a.cy + uy * a.radius;
        double p2x = b.cx - ux * b.radius;
        double p2y = b.cy - uy * b.radius;
        loc = {0.5 * (p1x + p2x), 0.5 * (p1y + p2y)};
    }
    return {gap <= 0.0 ? 0.0 : gap, loc};
}

inline std::pair<double, Pt> exact_pair_distance(const FittedPiece& a, const FittedPiece& b) {
    if (a.is_circle && b.is_circle) return circle_circle_distance(a, b);
    if (a.is_circle) return polygon_circle_distance(b, a);
    if (b.is_circle) return polygon_circle_distance(a, b);
    return polygon_polygon_distance(a, b);
}

}  // namespace geom
