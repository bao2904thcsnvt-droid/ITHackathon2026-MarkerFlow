#pragma once

#include "core/types.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace nesting::geom {

inline double cross(const Vec2& o, const Vec2& a, const Vec2& b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

inline double dist2(const Vec2& a, const Vec2& b) {
    double dx = a.x - b.x;
    double dy = a.y - b.y;
    return dx * dx + dy * dy;
}

inline double dist(const Vec2& a, const Vec2& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Closest point on segment [a, b] to point p, and squared distance.
inline Vec2 closest_point_on_segment(const Vec2& p, const Vec2& a, const Vec2& b) {
    double abx = b.x - a.x;
    double aby = b.y - a.y;
    double len2 = abx * abx + aby * aby;
    if (len2 <= 1e-24) return a;
    double t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / len2;
    if (t <= 0.0) return a;
    if (t >= 1.0) return b;
    return {a.x + t * abx, a.y + t * aby};
}

inline double point_segment_dist2(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 q = closest_point_on_segment(p, a, b);
    return dist2(p, q);
}

inline double point_segment_dist(const Vec2& p, const Vec2& a, const Vec2& b) {
    return std::sqrt(point_segment_dist2(p, a, b));
}

inline bool point_on_segment(const Vec2& p, const Vec2& a, const Vec2& b, double eps = 1e-11) {
    if (p.x < std::min(a.x, b.x) - eps || p.x > std::max(a.x, b.x) + eps ||
        p.y < std::min(a.y, b.y) - eps || p.y > std::max(a.y, b.y) + eps) {
        return false;
    }
    return point_segment_dist2(p, a, b) <= eps * eps;
}

// Closed segment intersection (including endpoints and collinear overlap).
inline bool segments_intersect(const Vec2& a, const Vec2& b, const Vec2& c, const Vec2& d) {
    // Fast AABB reject
    if (std::max(a.x, b.x) < std::min(c.x, d.x) - 1e-12 ||
        std::max(c.x, d.x) < std::min(a.x, b.x) - 1e-12 ||
        std::max(a.y, b.y) < std::min(c.y, d.y) - 1e-12 ||
        std::max(c.y, d.y) < std::min(a.y, b.y) - 1e-12) {
        return false;
    }

    auto sgn = [](double v) -> int {
        if (v > 1e-12) return 1;
        if (v < -1e-12) return -1;
        return 0;
    };

    int o1 = sgn(cross(a, b, c));
    int o2 = sgn(cross(a, b, d));
    int o3 = sgn(cross(c, d, a));
    int o4 = sgn(cross(c, d, b));

    if (o1 != o2 && o3 != o4) return true;
    if (o1 == 0 && point_on_segment(c, a, b)) return true;
    if (o2 == 0 && point_on_segment(d, a, b)) return true;
    if (o3 == 0 && point_on_segment(a, c, d)) return true;
    if (o4 == 0 && point_on_segment(b, c, d)) return true;
    return false;
}

// Exact distance between two line segments [a,b] and [c,d].
inline double segment_segment_dist2(const Vec2& a, const Vec2& b, const Vec2& c, const Vec2& d) {
    if (segments_intersect(a, b, c, d)) return 0.0;
    double d1 = point_segment_dist2(a, c, d);
    double d2 = point_segment_dist2(b, c, d);
    double d3 = point_segment_dist2(c, a, b);
    double d4 = point_segment_dist2(d, a, b);
    return std::min(std::min(d1, d2), std::min(d3, d4));
}

// Exact point-in-simple-polygon (returns true if inside or on boundary).
inline bool point_in_polygon(const Vec2& p, const std::vector<Vec2>& poly) {
    const size_t n = poly.size();
    if (n < 3) return false;
    bool inside = false;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const Vec2& a = poly[j];
        const Vec2& b = poly[i];
        if (point_on_segment(p, a, b, 1e-11)) return true;
        bool cond = ((a.y > p.y) != (b.y > p.y));
        if (cond) {
            double x_int = a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
            if (p.x < x_int) inside = !inside;
        }
    }
    return inside;
}

// Exact point-in-convex-CCW-polygon (inside or on boundary).
inline bool point_in_convex_ccw(const Vec2& p, const std::vector<Vec2>& poly, double eps = 1e-11) {
    const size_t n = poly.size();
    if (n < 3) return false;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        if (cross(a, b, p) < -eps) return false;
    }
    return true;
}

inline Vec2 rotate_vec(const Vec2& v, double c, double s) {
    return {v.x * c - v.y * s, v.x * s + v.y * c};
}

} // namespace nesting::geom
