#include "geometry/collision.hpp"
#include "geometry/vec2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace nesting::geom {

namespace {

inline Vec2 support_point(const std::vector<Vec2>& verts, const Vec2& dir) {
    size_t best_i = 0;
    double best_d = verts[0].x * dir.x + verts[0].y * dir.y;
    for (size_t i = 1; i < verts.size(); ++i) {
        double d = verts[i].x * dir.x + verts[i].y * dir.y;
        if (d > best_d) {
            best_d = d;
            best_i = i;
        }
    }
    return verts[best_i];
}

inline Vec2 minkowski_support(const std::vector<Vec2>& a, const std::vector<Vec2>& b, const Vec2& dir) {
    return support_point(a, dir) - support_point(b, -dir);
}

// Exact 2D SAT for two overlapping (or touching) convex CCW polygons.
// Returns minimum penetration depth >= 0 and unit normal `sep_dir` pushing A away from B.
// If actually strictly separated by some gap > 0, returns false (with `out_sep_gap` set).
bool sat_convex_penetration(const std::vector<Vec2>& a,
                            const std::vector<Vec2>& b,
                            double& out_pen,
                            Vec2& out_sep_dir) {
    double min_ov = std::numeric_limits<double>::infinity();
    Vec2 best_dir{1.0, 0.0};

    auto test_axes = [&](const std::vector<Vec2>& poly_src,
                         const std::vector<Vec2>& poly_other,
                         double dir_sign) -> bool {
        const size_t n = poly_src.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2& p0 = poly_src[i];
            const Vec2& p1 = poly_src[(i + 1) % n];
            double ex = p1.x - p0.x;
            double ey = p1.y - p0.y;
            double len2 = ex * ex + ey * ey;
            if (len2 < 1e-24) continue;
            double inv_l = 1.0 / std::sqrt(len2);
            // Outward normal of CCW edge (p0 -> p1)
            double nx = ey * inv_l;
            double ny = -ex * inv_l;

            // Since poly_src is convex CCW, max projection on its own outward normal is dot(p0, n)
            double max_src = p0.x * nx + p0.y * ny;
            double min_oth = std::numeric_limits<double>::infinity();
            for (const auto& q : poly_other) {
                double proj = q.x * nx + q.y * ny;
                if (proj < min_oth) min_oth = proj;
            }
            double ov = max_src - min_oth;
            if (ov < -1e-12) {
                // Strictly separated!
                return false;
            }
            if (ov < min_ov) {
                min_ov = ov;
                best_dir = {nx * dir_sign, ny * dir_sign};
            }
        }
        return true;
    };

    // Outward normal of A: separating A from B moves A along -n (dir_sign = -1)
    if (!test_axes(a, b, -1.0)) return false;
    // Outward normal of B: separating A from B moves A along +n (dir_sign = +1)
    if (!test_axes(b, a, +1.0)) return false;

    out_pen = std::max(0.0, min_ov);
    out_sep_dir = best_dir;
    return true;
}

inline bool origin_in_triangle(const Vec2& a, const Vec2& b, const Vec2& c) {
    double c1 = a.x * b.y - a.y * b.x; // cross(O, a, b) == cross(a, b, O)
    double c2 = b.x * c.y - b.y * c.x;
    double c3 = c.x * a.y - c.y * a.x;
    constexpr double eps = 1e-12;
    return (c1 >= -eps && c2 >= -eps && c3 >= -eps) ||
           (c1 <= eps && c2 <= eps && c3 <= eps);
}

// Compute closest point on segment [a, b] to origin, plus param t in [0, 1].
inline Vec2 closest_seg_to_origin(const Vec2& a, const Vec2& b, double& t_out) {
    Vec2 ab = b - a;
    double len2 = ab.norm2();
    if (len2 <= 1e-24) {
        t_out = 0.0;
        return a;
    }
    double t = -(a.x * ab.x + a.y * ab.y) / len2;
    if (t <= 0.0) {
        t_out = 0.0;
        return a;
    }
    if (t >= 1.0) {
        t_out = 1.0;
        return b;
    }
    t_out = t;
    return {a.x + t * ab.x, a.y + t * ab.y};
}

// Zero-copy boolean GJK check for convex part A shifted by (+dx_a, 0) vs convex part B.
bool convex_convex_collides_shifted_x(const TransformedPiece::WorldPart& a,
                                      double dx_a,
                                      const TransformedPiece::WorldPart& b,
                                      double g_safe) {
    // 1. Fast AABB reject
    if (a.aabb.max_x + dx_a + g_safe <= b.aabb.min_x ||
        b.aabb.max_x + g_safe <= a.aabb.min_x + dx_a ||
        a.aabb.max_y + g_safe <= b.aabb.min_y ||
        b.aabb.max_y + g_safe <= a.aabb.min_y) {
        return false;
    }

    // 2. Fast bounding circle reject
    Vec2 ca{a.centroid.x + dx_a, a.centroid.y};
    double r_sum = a.radius + b.radius + g_safe;
    if (dist2(ca, b.centroid) >= r_sum * r_sum) {
        return false;
    }

    const auto& va = a.verts;
    const auto& vb = b.verts;
    auto m_support = [&](const Vec2& dir) -> Vec2 {
        Vec2 p = minkowski_support(va, vb, dir);
        p.x += dx_a;
        return p;
    };

    Vec2 dir = b.centroid - ca;
    if (dir.norm2() < 1e-20) dir = {1.0, 0.0};

    Vec2 s0 = m_support(dir);
    double dn = dir.norm();
    if (s0.dot(dir) <= -g_safe * dn) return false;

    Vec2 simplex[2] = {s0, {0.0, 0.0}};
    int scount = 1;
    Vec2 closest = s0;
    dir = -closest;

    for (int iter = 0; iter < 20; ++iter) {
        double d2 = dir.norm2();
        if (d2 < 1e-20) return true;
        dn = std::sqrt(d2);
        Vec2 w = m_support(dir);

        if (w.dot(dir) <= -g_safe * dn) return false;
        if ((w - closest).dot(dir) <= 1e-10 * std::max(1.0, dn)) {
            return closest.norm2() < g_safe * g_safe;
        }

        if (scount == 1) {
            double t = 0.0;
            Vec2 c = closest_seg_to_origin(simplex[0], w, t);
            if (t <= 0.0) {
                closest = simplex[0];
            } else if (t >= 1.0) {
                simplex[0] = w;
                closest = w;
            } else {
                simplex[1] = w;
                scount = 2;
                closest = c;
            }
            dir = -closest;
        } else {
            if (origin_in_triangle(simplex[0], simplex[1], w)) return true;
            double t0 = 0.0, t1 = 0.0;
            Vec2 c0 = closest_seg_to_origin(simplex[0], w, t0);
            Vec2 c1 = closest_seg_to_origin(simplex[1], w, t1);
            if (c0.norm2() <= c1.norm2()) {
                closest = c0;
                if (t0 >= 1.0) { simplex[0] = w; scount = 1; }
                else if (t0 <= 0.0) { scount = 1; }
                else { simplex[1] = w; scount = 2; }
            } else {
                closest = c1;
                if (t1 >= 1.0) { simplex[0] = w; scount = 1; }
                else if (t1 <= 0.0) { simplex[0] = simplex[1]; scount = 1; }
                else { simplex[0] = simplex[1]; simplex[1] = w; scount = 2; }
            }
            dir = -closest;
        }
    }
    return closest.norm2() < g_safe * g_safe;
}

} // namespace

CollisionResult convex_convex_collision(const TransformedPiece::WorldPart& a,
                                        const TransformedPiece::WorldPart& b,
                                        double g_safe) {
    CollisionResult res;

    // 1. Fast bounding-circle reject
    double r_sum = a.radius + b.radius + g_safe;
    if (dist2(a.centroid, b.centroid) >= r_sum * r_sum) {
        return res;
    }

    // 2. Fast AABB reject
    if (!a.aabb.overlaps(b.aabb, g_safe)) {
        return res;
    }

    const auto& va = a.verts;
    const auto& vb = b.verts;

    // 3. 2D GJK exact distance with 1-iteration exact separation certificate
    Vec2 dir = b.centroid - a.centroid; // points from (A - B) centroid toward origin
    if (dir.norm2() < 1e-20) dir = {1.0, 0.0};

    Vec2 s0 = minkowski_support(va, vb, dir);
    double dn = dir.norm();
    // Exact early-exit certificate: if max dot(x, dir/dn) <= -g_safe, then dist(A,B) >= g_safe!
    if (s0.dot(dir) <= -g_safe * dn) {
        return res;
    }

    Vec2 simplex[2] = {s0, {0.0, 0.0}};
    int scount = 1;
    Vec2 closest = s0;
    dir = -closest;

    bool overlapped = false;
    for (int iter = 0; iter < 24; ++iter) {
        double d2 = dir.norm2();
        if (d2 < 1e-22) {
            overlapped = true;
            break;
        }
        dn = std::sqrt(d2);
        Vec2 w = minkowski_support(va, vb, dir);

        // Early-exit certificate: dist(A, B) >= -dot(w, dir/dn)
        double w_dot = w.dot(dir);
        if (w_dot <= -g_safe * dn) {
            return res;
        }

        // Convergence test: w makes no further progress toward origin along dir
        double progress = (w - closest).dot(dir);
        if (progress <= 1e-11 * std::max(1.0, dn)) {
            break;
        }

        if (scount == 1) {
            double t = 0.0;
            Vec2 c = closest_seg_to_origin(simplex[0], w, t);
            if (t <= 0.0) {
                closest = simplex[0];
            } else if (t >= 1.0) {
                simplex[0] = w;
                closest = w;
            } else {
                simplex[1] = w;
                scount = 2;
                closest = c;
            }
            dir = -closest;
        } else {
            // Triangle (simplex[0], simplex[1], w)
            if (origin_in_triangle(simplex[0], simplex[1], w)) {
                overlapped = true;
                break;
            }
            double t0 = 0.0, t1 = 0.0;
            Vec2 c0 = closest_seg_to_origin(simplex[0], w, t0);
            Vec2 c1 = closest_seg_to_origin(simplex[1], w, t1);
            if (c0.norm2() <= c1.norm2()) {
                closest = c0;
                if (t0 >= 1.0) {
                    simplex[0] = w;
                    scount = 1;
                } else if (t0 <= 0.0) {
                    scount = 1;
                } else {
                    simplex[1] = w;
                    scount = 2;
                }
            } else {
                closest = c1;
                if (t1 >= 1.0) {
                    simplex[0] = w;
                    scount = 1;
                } else if (t1 <= 0.0) {
                    simplex[0] = simplex[1];
                    scount = 1;
                } else {
                    simplex[0] = simplex[1];
                    simplex[1] = w;
                    scount = 2;
                }
            }
            dir = -closest;
        }
    }

    if (!overlapped) {
        double d = closest.norm();
        if (d >= g_safe) {
            return res;
        }
        if (d > 1e-9) {
            res.collides = true;
            res.violation = g_safe - d;
            // closest = p_A - p_B, so moving A along +closest pushes A away from B!
            res.sep_dir = closest / d;
            return res;
        }
        // d <= 1e-9: touching -> fall through to SAT
    }

    // Overlapping or touching: compute exact SAT penetration depth & MTV
    double pen = 0.0;
    Vec2 sep_dir{1.0, 0.0};
    if (sat_convex_penetration(va, vb, pen, sep_dir)) {
        res.collides = true;
        res.violation = pen + g_safe;
        res.sep_dir = sep_dir;
        return res;
    }

    // Rare boundary case where GJK thought touching due to eps while SAT found tiny gap
    double d = closest.norm();
    if (d < g_safe) {
        res.collides = true;
        res.violation = g_safe - d;
        res.sep_dir = (d > 1e-12) ? (closest / d) : sep_dir;
    }
    return res;
}

CollisionResult convex_circle_collision(const TransformedPiece::WorldPart& poly_part,
                                        const Vec2& circle_center,
                                        double circle_radius,
                                        double g_safe) {
    CollisionResult res;
    const double req = circle_radius + g_safe;
    const double r_sum = poly_part.radius + req;
    if (dist2(poly_part.centroid, circle_center) >= r_sum * r_sum) {
        return res;
    }
    if (circle_center.x + req <= poly_part.aabb.min_x ||
        circle_center.x - req >= poly_part.aabb.max_x ||
        circle_center.y + req <= poly_part.aabb.min_y ||
        circle_center.y - req >= poly_part.aabb.max_y) {
        return res;
    }

    const auto& v = poly_part.verts;
    const size_t n = v.size();

    // Check if circle_center is inside convex CCW part; simultaneously track closest edge
    bool inside = true;
    double min_edge_d2 = std::numeric_limits<double>::infinity();
    Vec2 best_closest_pt = v[0];
    double min_in_dist = std::numeric_limits<double>::infinity();
    Vec2 best_in_out_normal{1.0, 0.0};

    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = v[i];
        const Vec2& b = v[(i + 1) % n];
        double ex = b.x - a.x;
        double ey = b.y - a.y;
        double len2 = ex * ex + ey * ey;
        if (len2 < 1e-24) continue;
        double cr = ex * (circle_center.y - a.y) - ey * (circle_center.x - a.x);
        if (cr < -1e-11) {
            inside = false;
        } else if (inside) {
            double inv_l = 1.0 / std::sqrt(len2);
            double d_in = cr * inv_l; // perpendicular distance inside edge
            if (d_in < min_in_dist) {
                min_in_dist = d_in;
                // Outward normal of edge pushes circle OUT; so moving poly AWAY from circle is -out_n
                best_in_out_normal = {ey * inv_l, -ex * inv_l};
            }
        }
        Vec2 q = closest_point_on_segment(circle_center, a, b);
        double d2 = dist2(circle_center, q);
        if (d2 < min_edge_d2) {
            min_edge_d2 = d2;
            best_closest_pt = q;
        }
    }

    if (inside) {
        res.collides = true;
        res.violation = min_in_dist + req;
        // Moving polygon away from circle moves along -best_in_out_normal
        res.sep_dir = -best_in_out_normal;
        return res;
    }

    double d = std::sqrt(min_edge_d2);
    if (d >= req) return res;

    res.collides = true;
    res.violation = req - d;
    if (d > 1e-12) {
        // best_closest_pt is on polygon; vector pushing polygon away from circle is (best_closest_pt - circle_center) / d
        res.sep_dir = (best_closest_pt - circle_center) / d;
    } else {
        Vec2 diff = poly_part.centroid - circle_center;
        double dn = diff.norm();
        res.sep_dir = (dn > 1e-12) ? (diff / dn) : Vec2{1.0, 0.0};
    }
    return res;
}

CollisionResult circle_circle_collision(const Vec2& c1, double r1,
                                        const Vec2& c2, double r2,
                                        double g_safe) {
    CollisionResult res;
    double req = r1 + r2 + g_safe;
    double dx = c1.x - c2.x;
    double dy = c1.y - c2.y;
    double d2 = dx * dx + dy * dy;
    if (d2 >= req * req) return res;

    double d = std::sqrt(d2);
    res.collides = true;
    res.violation = req - d;
    if (d > 1e-12) {
        res.sep_dir = {dx / d, dy / d};
    } else {
        res.sep_dir = {1.0, 0.0};
    }
    return res;
}

CollisionResult piece_piece_collision(const TransformedPiece& a, const PieceModel& ma,
                                      const TransformedPiece& b, const PieceModel& mb,
                                      double g_safe) {
    CollisionResult res;

    // 1. Whole-piece bounding circle reject
    double r_sum = ma.bound_radius + mb.bound_radius + g_safe;
    if (dist2({a.pose.x, a.pose.y}, {b.pose.x, b.pose.y}) >= r_sum * r_sum) {
        return res;
    }

    // 2. Whole-piece AABB reject
    if (!a.aabb.overlaps(b.aabb, g_safe)) {
        return res;
    }

    // 3. Dispatch by shape kinds
    if (ma.kind == ShapeKind::Circle && mb.kind == ShapeKind::Circle) {
        return circle_circle_collision({a.pose.x, a.pose.y}, ma.radius,
                                       {b.pose.x, b.pose.y}, mb.radius, g_safe);
    }

    if (ma.kind == ShapeKind::Polygon && mb.kind == ShapeKind::Circle) {
        if (!a.hull.verts.empty() &&
            !convex_circle_collision(a.hull, {b.pose.x, b.pose.y}, mb.radius, g_safe).collides) {
            return res;
        }
        double max_v = 0.0;
        double sum_v = 0.0;
        Vec2 weighted_dir{0.0, 0.0};
        int best_pa = -1;
        for (int pa = 0; pa < static_cast<int>(a.parts.size()); ++pa) {
            auto r = convex_circle_collision(a.parts[pa], {b.pose.x, b.pose.y}, mb.radius, g_safe);
            if (r.collides) {
                sum_v += r.violation;
                weighted_dir += r.sep_dir * r.violation;
                if (r.violation > max_v) {
                    max_v = r.violation;
                    best_pa = pa;
                }
            }
        }
        if (best_pa >= 0) {
            res.collides = true;
            res.violation = max_v + 0.15 * (sum_v - max_v);
            double wn = weighted_dir.norm();
            res.sep_dir = (wn > 1e-12) ? (weighted_dir / wn) : Vec2{1.0, 0.0};
            res.part_a = best_pa;
            res.part_b = -1;
        }
        return res;
    }

    if (ma.kind == ShapeKind::Circle && mb.kind == ShapeKind::Polygon) {
        if (!b.hull.verts.empty() &&
            !convex_circle_collision(b.hull, {a.pose.x, a.pose.y}, ma.radius, g_safe).collides) {
            return res;
        }
        double max_v = 0.0;
        double sum_v = 0.0;
        Vec2 weighted_dir{0.0, 0.0};
        int best_pb = -1;
        for (int pb = 0; pb < static_cast<int>(b.parts.size()); ++pb) {
            auto r = convex_circle_collision(b.parts[pb], {a.pose.x, a.pose.y}, ma.radius, g_safe);
            if (r.collides) {
                // Negate sep_dir because convex_circle pushes polygon B away from circle A
                Vec2 dir_a = -r.sep_dir;
                sum_v += r.violation;
                weighted_dir += dir_a * r.violation;
                if (r.violation > max_v) {
                    max_v = r.violation;
                    best_pb = pb;
                }
            }
        }
        if (best_pb >= 0) {
            res.collides = true;
            res.violation = max_v + 0.15 * (sum_v - max_v);
            double wn = weighted_dir.norm();
            res.sep_dir = (wn > 1e-12) ? (weighted_dir / wn) : Vec2{1.0, 0.0};
            res.part_a = -1;
            res.part_b = best_pb;
        }
        return res;
    }

    // 4. Polygon - Polygon via whole-piece hull reject + convex part decomposition
    const int npa = static_cast<int>(a.parts.size());
    const int npb = static_cast<int>(b.parts.size());
    if (npa > 1 || npb > 1) {
        const auto& ha = a.hull.verts.empty() ? a.parts[0] : a.hull;
        const auto& hb = b.hull.verts.empty() ? b.parts[0] : b.hull;
        if (!convex_convex_collides_shifted_x(ha, 0.0, hb, g_safe)) {
            return res;
        }
    }

    double max_v = 0.0;
    double sum_v = 0.0;
    Vec2 weighted_dir{0.0, 0.0};
    int best_pa = -1, best_pb = -1;

    for (int pa = 0; pa < npa; ++pa) {
        const auto& partA = a.parts[pa];
        if (!partA.aabb.overlaps(b.aabb, g_safe)) continue;
        for (int pb = 0; pb < npb; ++pb) {
            const auto& partB = b.parts[pb];
            if (!partA.aabb.overlaps(partB.aabb, g_safe)) continue;
            auto r = convex_convex_collision(partA, partB, g_safe);
            if (r.collides) {
                sum_v += r.violation;
                weighted_dir += r.sep_dir * r.violation;
                if (r.violation > max_v) {
                    max_v = r.violation;
                    best_pa = pa;
                    best_pb = pb;
                }
            }
        }
    }

    if (best_pa >= 0) {
        res.collides = true;
        res.violation = max_v + 0.15 * (sum_v - max_v);
        double wn = weighted_dir.norm();
        res.sep_dir = (wn > 1e-12) ? (weighted_dir / wn) : Vec2{1.0, 0.0};
        res.part_a = best_pa;
        res.part_b = best_pb;
    }
    return res;
}

bool pieces_collide_fast(const TransformedPiece& a, const PieceModel& ma,
                         const TransformedPiece& b, const PieceModel& mb,
                         double g_safe,
                         int* out_part_a,
                         int* out_part_b) {
    double r_sum = ma.bound_radius + mb.bound_radius + g_safe;
    if (dist2({a.pose.x, a.pose.y}, {b.pose.x, b.pose.y}) >= r_sum * r_sum) {
        return false;
    }
    if (!a.aabb.overlaps(b.aabb, g_safe)) {
        return false;
    }

    if (ma.kind == ShapeKind::Circle && mb.kind == ShapeKind::Circle) {
        bool c = circle_circle_collision({a.pose.x, a.pose.y}, ma.radius,
                                         {b.pose.x, b.pose.y}, mb.radius, g_safe).collides;
        if (c && out_part_a) *out_part_a = -1;
        if (c && out_part_b) *out_part_b = -1;
        return c;
    }

    if (ma.kind == ShapeKind::Polygon && mb.kind == ShapeKind::Circle) {
        if (!a.hull.verts.empty() &&
            !convex_circle_collision(a.hull, {b.pose.x, b.pose.y}, mb.radius, g_safe).collides) {
            return false;
        }
        for (int pa = 0; pa < static_cast<int>(a.parts.size()); ++pa) {
            if (convex_circle_collision(a.parts[pa], {b.pose.x, b.pose.y}, mb.radius, g_safe).collides) {
                if (out_part_a) *out_part_a = pa;
                if (out_part_b) *out_part_b = -1;
                return true;
            }
        }
        return false;
    }

    if (ma.kind == ShapeKind::Circle && mb.kind == ShapeKind::Polygon) {
        if (!b.hull.verts.empty() &&
            !convex_circle_collision(b.hull, {a.pose.x, a.pose.y}, ma.radius, g_safe).collides) {
            return false;
        }
        for (int pb = 0; pb < static_cast<int>(b.parts.size()); ++pb) {
            if (convex_circle_collision(b.parts[pb], {a.pose.x, a.pose.y}, ma.radius, g_safe).collides) {
                if (out_part_a) *out_part_a = -1;
                if (out_part_b) *out_part_b = pb;
                return true;
            }
        }
        return false;
    }

    const int npa = static_cast<int>(a.parts.size());
    const int npb = static_cast<int>(b.parts.size());
    if (npa > 1 || npb > 1) {
        const auto& ha = a.hull.verts.empty() ? a.parts[0] : a.hull;
        const auto& hb = b.hull.verts.empty() ? b.parts[0] : b.hull;
        if (!convex_convex_collides_shifted_x(ha, 0.0, hb, g_safe)) {
            return false;
        }
    }
    for (int pa = 0; pa < npa; ++pa) {
        const auto& partA = a.parts[pa];
        if (!partA.aabb.overlaps(b.aabb, g_safe)) continue;
        for (int pb = 0; pb < npb; ++pb) {
            const auto& partB = b.parts[pb];
            if (!partA.aabb.overlaps(partB.aabb, g_safe)) continue;
            if (convex_convex_collides_shifted_x(partA, 0.0, partB, g_safe)) {
                if (out_part_a) *out_part_a = pa;
                if (out_part_b) *out_part_b = pb;
                return true;
            }
        }
    }
    return false;
}

double exact_part_slide_right_dx(const TransformedPiece& a, const PieceModel& ma, int part_a,
                                 const TransformedPiece& b, const PieceModel& mb, int part_b,
                                 double g_safe, double tol) {
    // Circle - Circle: exact closed form!
    if (ma.kind == ShapeKind::Circle && mb.kind == ShapeKind::Circle) {
        double req = ma.radius + mb.radius + g_safe;
        double dy = a.pose.y - b.pose.y;
        double rem2 = req * req - dy * dy;
        if (rem2 <= 0.0) return 0.0;
        double target_x = b.pose.x + std::sqrt(rem2) + 1e-6;
        return std::max(0.0, target_x - a.pose.x);
    }

    double a_min_x = (ma.kind == ShapeKind::Circle) ? (a.pose.x - ma.radius) : a.parts[part_a].aabb.min_x;
    double b_max_x = (mb.kind == ShapeKind::Circle) ? (b.pose.x + mb.radius) : b.parts[part_b].aabb.max_x;
    double hi = std::max(0.0, b_max_x - a_min_x + g_safe + 1e-4);
    double lo = 0.0;
    if (hi <= 0.0) return 0.0;

    // ZERO-COPY shifted collision lambda (0 heap allocations!)
    auto shifted_collides = [&](double dx) -> bool {
        if (ma.kind == ShapeKind::Circle && mb.kind == ShapeKind::Polygon) {
            return convex_circle_collision(b.parts[part_b], {a.pose.x + dx, a.pose.y}, ma.radius, g_safe).collides;
        }
        if (mb.kind == ShapeKind::Circle) {
            // Shifting poly A by (+dx, 0) is identical to shifting circle B by (-dx, 0)! Zero copy!
            return convex_circle_collision(a.parts[part_a], {b.pose.x - dx, b.pose.y}, mb.radius, g_safe).collides;
        }
        return convex_convex_collides_shifted_x(a.parts[part_a], dx, b.parts[part_b], g_safe);
    };

    if (!shifted_collides(0.0)) return 0.0;

    while (hi - lo > tol) {
        double mid = 0.5 * (lo + hi);
        if (shifted_collides(mid)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return hi;
}

// Zero-copy boolean GJK check for convex part A shifted by (+dx_a, 0) vs convex part B.
bool convex_convex_collides_shifted_x(const TransformedPiece::WorldPart& a,
                                      double dx_a,
                                      const TransformedPiece::WorldPart& b,
                                      double g_safe) {
    // 1. Fast AABB reject
    if (a.aabb.max_x + dx_a + g_safe <= b.aabb.min_x ||
        b.aabb.max_x + g_safe <= a.aabb.min_x + dx_a ||
        a.aabb.max_y + g_safe <= b.aabb.min_y ||
        b.aabb.max_y + g_safe <= a.aabb.min_y) {
        return false;
    }

    // 2. Fast bounding circle reject
    Vec2 ca{a.centroid.x + dx_a, a.centroid.y};
    double r_sum = a.radius + b.radius + g_safe;
    if (dist2(ca, b.centroid) >= r_sum * r_sum) {
        return false;
    }

    const auto& va = a.verts;
    const auto& vb = b.verts;
    auto m_support = [&](const Vec2& dir) -> Vec2 {
        Vec2 p = minkowski_support(va, vb, dir);
        p.x += dx_a;
        return p;
    };

    Vec2 dir = b.centroid - ca;
    if (dir.norm2() < 1e-20) dir = {1.0, 0.0};

    Vec2 s0 = m_support(dir);
    double dn = dir.norm();
    if (s0.dot(dir) <= -g_safe * dn) return false;

    Vec2 simplex[2] = {s0, {0.0, 0.0}};
    int scount = 1;
    Vec2 closest = s0;
    dir = -closest;

    for (int iter = 0; iter < 20; ++iter) {
        double d2 = dir.norm2();
        if (d2 < 1e-20) return true;
        dn = std::sqrt(d2);
        Vec2 w = m_support(dir);

        if (w.dot(dir) <= -g_safe * dn) return false;
        if ((w - closest).dot(dir) <= 1e-10 * std::max(1.0, dn)) {
            return closest.norm2() < g_safe * g_safe;
        }

        if (scount == 1) {
            double t = 0.0;
            Vec2 c = closest_seg_to_origin(simplex[0], w, t);
            if (t <= 0.0) {
                closest = simplex[0];
            } else if (t >= 1.0) {
                simplex[0] = w;
                closest = w;
            } else {
                simplex[1] = w;
                scount = 2;
                closest = c;
            }
            dir = -closest;
        } else {
            if (origin_in_triangle(simplex[0], simplex[1], w)) return true;
            double t0 = 0.0, t1 = 0.0;
            Vec2 c0 = closest_seg_to_origin(simplex[0], w, t0);
            Vec2 c1 = closest_seg_to_origin(simplex[1], w, t1);
            if (c0.norm2() <= c1.norm2()) {
                closest = c0;
                if (t0 >= 1.0) { simplex[0] = w; scount = 1; }
                else if (t0 <= 0.0) { scount = 1; }
                else { simplex[1] = w; scount = 2; }
            } else {
                closest = c1;
                if (t1 >= 1.0) { simplex[0] = w; scount = 1; }
                else if (t1 <= 0.0) { simplex[0] = simplex[1]; scount = 1; }
                else { simplex[0] = simplex[1]; simplex[1] = w; scount = 2; }
            }
            dir = -closest;
        }
    }
    return closest.norm2() < g_safe * g_safe;
}

} // namespace nesting::geom
