#include "geometry/polygon.hpp"
#include "geometry/vec2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace nesting::geom {

double polygon_signed_area(const std::vector<Vec2>& poly) {
    const size_t n = poly.size();
    if (n < 3) return 0.0;
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        s += a.x * b.y - b.x * a.y;
    }
    return 0.5 * s;
}

double polygon_area(const std::vector<Vec2>& poly) {
    return std::abs(polygon_signed_area(poly));
}

double polygon_perimeter(const std::vector<Vec2>& poly) {
    const size_t n = poly.size();
    if (n < 2) return 0.0;
    double p = 0.0;
    for (size_t i = 0; i < n; ++i) {
        p += dist(poly[i], poly[(i + 1) % n]);
    }
    return p;
}

Vec2 polygon_centroid(const std::vector<Vec2>& poly) {
    const size_t n = poly.size();
    if (n == 0) return {0.0, 0.0};
    double a2 = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& p0 = poly[i];
        const Vec2& p1 = poly[(i + 1) % n];
        double cr = p0.x * p1.y - p1.x * p0.y;
        a2 += cr;
        cx += (p0.x + p1.x) * cr;
        cy += (p0.y + p1.y) * cr;
    }
    if (std::abs(a2) > 1e-12) {
        return {cx / (3.0 * a2), cy / (3.0 * a2)};
    }
    Vec2 avg{0.0, 0.0};
    for (const auto& p : poly) avg += p;
    return avg / static_cast<double>(n);
}

std::vector<Vec2> clean_collinear_vertices(const std::vector<Vec2>& poly, double tol) {
    if (poly.size() <= 3) return poly;

    // Step 1: remove consecutive duplicates
    std::vector<Vec2> cur;
    cur.reserve(poly.size());
    for (const auto& p : poly) {
        if (cur.empty() || dist2(cur.back(), p) > tol * tol) {
            cur.push_back(p);
        }
    }
    while (cur.size() > 3 && dist2(cur.front(), cur.back()) <= tol * tol) {
        cur.pop_back();
    }
    if (cur.size() <= 3) return cur;

    // Step 2: iteratively remove ONLY strictly collinear intermediate vertices
    // (lies on segment [prev, next] within tol, never removing hairpin vertices).
    bool changed = true;
    while (changed && cur.size() > 3) {
        changed = false;
        std::vector<Vec2> next_v;
        next_v.reserve(cur.size());
        const size_t n = cur.size();
        for (size_t i = 0; i < n; ++i) {
            const Vec2& prev = next_v.empty() ? cur[(i + n - 1) % n] : next_v.back();
            const Vec2& curr = cur[i];
            const Vec2& nxt = cur[(i + 1) % n];
            // Check if curr lies strictly on segment [prev, nxt]
            Vec2 d = nxt - prev;
            double len2 = d.norm2();
            if (len2 > 1e-24) {
                double t = ((curr.x - prev.x) * d.x + (curr.y - prev.y) * d.y) / len2;
                if (t >= -1e-12 && t <= 1.0 + 1e-12) {
                    Vec2 proj = prev + d * std::clamp(t, 0.0, 1.0);
                    if (dist2(curr, proj) <= tol * tol) {
                        changed = true;
                        continue; // skip strictly collinear vertex
                    }
                }
            }
            next_v.push_back(curr);
        }
        if (next_v.size() >= 3) {
            cur.swap(next_v);
        } else {
            break;
        }
    }
    return cur;
}

std::vector<Vec2> simplify_outer_reflex_ccw(const std::vector<Vec2>& clean_ccw, double max_dev) {
    const size_t n0 = clean_ccw.size();
    if (n0 <= 4 || max_dev <= 0.0) return clean_ccw;

    // Keep original indices of active vertices so we can verify exact max deviation against
    // ALL absorbed original vertices (zero cumulative drift!).
    std::vector<size_t> active(n0);
    for (size_t i = 0; i < n0; ++i) active[i] = i;

    auto point_in_tri_ccw = [](const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) {
        return cross(a, b, p) >= -1e-11 && cross(b, c, p) >= -1e-11 && cross(c, a, p) >= -1e-11;
    };

    bool changed = true;
    while (changed && active.size() > 3) {
        changed = false;
        const size_t m = active.size();
        size_t best_pos = m;
        double best_dev = max_dev + 1.0;

        for (size_t pos = 0; pos < m; ++pos) {
            size_t ip = active[(pos + m - 1) % m];
            size_t ic = active[pos];
            size_t in = active[(pos + 1) % m];
            const Vec2& vp = clean_ccw[ip];
            const Vec2& vc = clean_ccw[ic];
            const Vec2& vn = clean_ccw[in];

            // Must be strictly reflex (or collinear): cross(vp, vc, vn) <= 1e-12
            double cr = cross(vp, vc, vn);
            if (cr > 1e-12) continue;

            // Check exact deviation of ALL original vertices in the circular span (ip -> in)
            // against the proposed replacement chord [vp, vn].
            double worst_d = 0.0;
            bool ok_span = true;
            Vec2 seg = vn - vp;
            double seg_len2 = seg.norm2();
            if (seg_len2 < 1e-18) continue;

            for (size_t k = (ip + 1) % n0; k != in; k = (k + 1) % n0) {
                const Vec2& vk = clean_ccw[k];
                // Must lie on the inward/reflex side of chord (vp -> vn) or within 1e-9 of it
                double side = cross(vp, vn, vk);
                if (side < -1e-9) {
                    ok_span = false;
                    break;
                }
                double t = ((vk.x - vp.x) * seg.x + (vk.y - vp.y) * seg.y) / seg_len2;
                if (t < -1e-6 || t > 1.0 + 1e-6) {
                    ok_span = false;
                    break;
                }
                double d = point_segment_dist(vk, vp, vn);
                if (d > worst_d) worst_d = d;
                if (worst_d > max_dev) {
                    ok_span = false;
                    break;
                }
            }
            if (!ok_span || worst_d >= best_dev) continue;

            // Ensure no other active vertex falls inside the added exterior CCW triangle (vp, vn, vc)
            bool clean_tri = true;
            for (size_t j = 0; j < m; ++j) {
                size_t iv = active[j];
                if (iv == ip || iv == ic || iv == in) continue;
                if (point_in_tri_ccw(clean_ccw[iv], vp, vn, vc)) {
                    clean_tri = false;
                    break;
                }
            }
            if (!clean_tri) continue;

            // Ensure new chord [vp, vn] does not intersect any non-adjacent active edge
            bool clean_edges = true;
            for (size_t j = 0; j < m; ++j) {
                size_t jn = (j + 1) % m;
                size_t u = active[j];
                size_t v = active[jn];
                if (u == ip || u == ic || u == in || v == ip || v == ic || v == in) continue;
                if (segments_intersect(vp, vn, clean_ccw[u], clean_ccw[v])) {
                    clean_edges = false;
                    break;
                }
            }
            if (!clean_edges) continue;

            best_dev = worst_d;
            best_pos = pos;
        }

        if (best_pos < m) {
            active.erase(active.begin() + static_cast<std::ptrdiff_t>(best_pos));
            changed = true;
        }
    }

    std::vector<Vec2> out;
    out.reserve(active.size());
    for (size_t idx : active) out.push_back(clean_ccw[idx]);
    return out;
}

bool is_convex_ccw(const std::vector<Vec2>& poly, double tol) {
    const size_t n = poly.size();
    if (n < 3) return false;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        const Vec2& c = poly[(i + 2) % n];
        if (cross(a, b, c) < -tol) return false;
    }
    return true;
}

std::vector<Vec2> convex_hull_ccw(const std::vector<Vec2>& pts) {
    if (pts.size() <= 1) return pts;
    std::vector<Vec2> p = pts;
    std::sort(p.begin(), p.end(), [](const Vec2& a, const Vec2& b) {
        if (a.x != b.x) return a.x < b.x;
        return a.y < b.y;
    });
    // Deduplicate
    std::vector<Vec2> uniq;
    uniq.reserve(p.size());
    for (const auto& v : p) {
        if (uniq.empty() || dist2(uniq.back(), v) > 1e-20) {
            uniq.push_back(v);
        }
    }
    if (uniq.size() <= 2) return uniq;

    std::vector<Vec2> h;
    h.reserve(uniq.size() * 2);
    for (const auto& v : uniq) {
        while (h.size() >= 2 && cross(h[h.size() - 2], h[h.size() - 1], v) <= 1e-12) {
            h.pop_back();
        }
        h.push_back(v);
    }
    const size_t lower_sz = h.size();
    for (int i = static_cast<int>(uniq.size()) - 2; i >= 0; --i) {
        const auto& v = uniq[i];
        while (h.size() > lower_sz && cross(h[h.size() - 2], h[h.size() - 1], v) <= 1e-12) {
            h.pop_back();
        }
        h.push_back(v);
    }
    h.pop_back();
    return h;
}

OBBInfo compute_min_area_obb(const std::vector<Vec2>& hull_ccw) {
    OBBInfo best;
    best.area = std::numeric_limits<double>::infinity();
    const size_t n = hull_ccw.size();
    if (n < 2) {
        best.area = 0.0;
        return best;
    }

    for (size_t i = 0; i < n; ++i) {
        Vec2 edge = hull_ccw[(i + 1) % n] - hull_ccw[i];
        double len = edge.norm();
        if (len < 1e-12) continue;
        double ux = edge.x / len;
        double uy = edge.y / len;
        // Rotation angle that rotates this edge onto +x axis is -atan2(uy, ux)
        double min_x = std::numeric_limits<double>::infinity();
        double max_x = -std::numeric_limits<double>::infinity();
        double min_y = std::numeric_limits<double>::infinity();
        double max_y = -std::numeric_limits<double>::infinity();
        for (const auto& p : hull_ccw) {
            double rx = p.x * ux + p.y * uy;
            double ry = -p.x * uy + p.y * ux;
            if (rx < min_x) min_x = rx;
            if (rx > max_x) max_x = rx;
            if (ry < min_y) min_y = ry;
            if (ry > max_y) max_y = ry;
        }
        double w = max_x - min_x;
        double h = max_y - min_y;
        double area = w * h;
        if (area < best.area) {
            best.area = area;
            double theta = normalize_angle(-std::atan2(uy, ux));
            if (w >= h) {
                best.width = w;
                best.height = h;
                best.angle = theta;
            } else {
                best.width = h;
                best.height = w;
                best.angle = normalize_angle(theta + kPi * 0.5);
            }
        }
    }
    return best;
}

std::vector<ConcavePocket> detect_concave_pockets(const std::vector<Vec2>& clean_ccw,
                                                  const std::vector<Vec2>& hull_ccw) {
    std::vector<ConcavePocket> pockets;
    const size_t n = clean_ccw.size();
    const size_t hn = hull_ccw.size();
    if (n < 4 || hn < 3) return pockets;

    // Mark which polygon vertices lie on the convex hull
    std::vector<int> hull_indices;
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < hn; ++j) {
            if (dist2(clean_ccw[i], hull_ccw[j]) < 1e-10) {
                hull_indices.push_back(static_cast<int>(i));
                break;
            }
        }
    }
    if (hull_indices.size() < 2) return pockets;

    // Each gap between consecutive hull vertices along the polygon cycle is a pocket candidate
    for (size_t k = 0; k < hull_indices.size(); ++k) {
        int i0 = hull_indices[k];
        int i1 = hull_indices[(k + 1) % hull_indices.size()];
        int steps = (i1 - i0 + static_cast<int>(n)) % static_cast<int>(n);
        if (steps <= 1) continue; // adjacent on polygon => convex hull edge itself

        std::vector<Vec2> chain;
        chain.reserve(steps + 1);
        for (int s = 0; s <= steps; ++s) {
            chain.push_back(clean_ccw[(i0 + s) % n]);
        }
        double parea = polygon_area(chain);
        if (parea < 25.0) continue; // ignore microscopic concavities

        // Estimate pocket interior point: midpoint between bridge midpoint and deepest reflex vertex
        Vec2 bridge_mid = 0.5 * (chain.front() + chain.back());
        Vec2 bridge_dir = chain.back() - chain.front();
        double blen = bridge_dir.norm();
        if (blen < 1e-9) continue;
        // Outward normal of CCW hull bridge (i0 -> i1) is (dy, -dx)/len
        Vec2 out_n{bridge_dir.y / blen, -bridge_dir.x / blen};

        double max_depth = 0.0;
        Vec2 deepest = bridge_mid;
        for (size_t m = 1; m + 1 < chain.size(); ++m) {
            double depth = (bridge_mid - chain[m]).dot(out_n);
            if (depth > max_depth) {
                max_depth = depth;
                deepest = chain[m];
            }
        }
        if (max_depth < 3.0) continue;

        // Candidate interior point inside the pocket (strictly outside main polygon)
        Vec2 cand = polygon_centroid(chain);
        if (point_in_polygon(cand, clean_ccw)) {
            cand = 0.5 * (bridge_mid + deepest);
        }
        if (point_in_polygon(cand, clean_ccw)) {
            // Try samples along segment from deepest toward bridge_mid
            for (double t : {0.75, 0.85, 0.92, 0.65, 0.5}) {
                Vec2 p = deepest * (1.0 - t) + bridge_mid * t;
                if (!point_in_polygon(p, clean_ccw)) {
                    cand = p;
                    break;
                }
            }
        }
        if (point_in_polygon(cand, clean_ccw)) continue;

        double min_d = std::numeric_limits<double>::infinity();
        for (size_t e = 0; e < n; ++e) {
            double d = point_segment_dist(cand, clean_ccw[e], clean_ccw[(e + 1) % n]);
            if (d < min_d) min_d = d;
        }
        if (min_d > 1.5) {
            ConcavePocket pk;
            pk.centroid = cand;
            pk.area = parea;
            pk.max_radius = min_d;
            pk.opening_dir = out_n;
            pockets.push_back(pk);
        }
    }

    std::sort(pockets.begin(), pockets.end(),
              [](const ConcavePocket& a, const ConcavePocket& b) { return a.area > b.area; });
    return pockets;
}

double exact_polygon_polygon_distance(const std::vector<Vec2>& a, const std::vector<Vec2>& b) {
    const size_t na = a.size();
    const size_t nb = b.size();
    if (na < 3 || nb < 3) return 0.0;

    // 1. Check any edge-edge intersection
    for (size_t i = 0; i < na; ++i) {
        const Vec2& a0 = a[i];
        const Vec2& a1 = a[(i + 1) % na];
        for (size_t j = 0; j < nb; ++j) {
            const Vec2& b0 = b[j];
            const Vec2& b1 = b[(j + 1) % nb];
            if (segments_intersect(a0, a1, b0, b1)) {
                return 0.0;
            }
        }
    }

    // 2. Check containment (one polygon completely inside the other)
    if (point_in_polygon(a[0], b) || point_in_polygon(b[0], a)) {
        return 0.0;
    }

    // 3. Disjoint simple polygons: exact Euclidean distance is min vertex-to-edge distance both ways
    double min_d2 = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < na; ++i) {
        const Vec2& p = a[i];
        for (size_t j = 0; j < nb; ++j) {
            double d2 = point_segment_dist2(p, b[j], b[(j + 1) % nb]);
            if (d2 < min_d2) min_d2 = d2;
        }
    }
    for (size_t j = 0; j < nb; ++j) {
        const Vec2& p = b[j];
        for (size_t i = 0; i < na; ++i) {
            double d2 = point_segment_dist2(p, a[i], a[(i + 1) % na]);
            if (d2 < min_d2) min_d2 = d2;
        }
    }
    return std::sqrt(min_d2);
}

double exact_polygon_circle_distance(const std::vector<Vec2>& poly, const Vec2& center, double radius) {
    if (point_in_polygon(center, poly)) return 0.0;
    double min_d2 = std::numeric_limits<double>::infinity();
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        double d2 = point_segment_dist2(center, poly[i], poly[(i + 1) % n]);
        if (d2 < min_d2) min_d2 = d2;
    }
    double d = std::sqrt(min_d2) - radius;
    return d > 0.0 ? d : 0.0;
}

} // namespace nesting::geom
