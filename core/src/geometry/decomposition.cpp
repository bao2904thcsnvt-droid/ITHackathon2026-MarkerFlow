#include "geometry/decomposition.hpp"
#include "geometry/polygon.hpp"
#include "geometry/vec2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace nesting::geom {

namespace {

ConvexPart make_convex_part(const std::vector<Vec2>& verts) {
    ConvexPart cp;
    cp.verts = verts;
    cp.centroid = polygon_centroid(verts);
    double max_r2 = 0.0;
    for (const auto& v : verts) {
        cp.local_aabb.expand(v);
        double r2 = dist2(cp.centroid, v);
        if (r2 > max_r2) max_r2 = r2;
    }
    cp.radius = std::sqrt(max_r2);
    return cp;
}

bool point_in_triangle_inclusive(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c, double eps) {
    double c1 = cross(a, b, p);
    double c2 = cross(b, c, p);
    double c3 = cross(c, a, p);
    return c1 >= -eps && c2 >= -eps && c3 >= -eps;
}

// Triangulate simple CCW polygon into index triangles using quality-aware ear clipping.
std::vector<std::vector<int>> ear_clip_triangulate(const std::vector<Vec2>& poly) {
    const int n = static_cast<int>(poly.size());
    std::vector<std::vector<int>> tris;
    if (n < 3) return tris;
    if (n == 3) {
        tris.push_back({0, 1, 2});
        return tris;
    }

    std::vector<int> idx(n);
    std::iota(idx.begin(), idx.end(), 0);
    tris.reserve(n - 2);

    while (idx.size() > 3) {
        const size_t m = idx.size();
        int best_ear = -1;
        double best_score = -1.0;

        // Try strict tolerance first, then relax if nearly degenerate
        const double tolerances[3] = {1e-11, 1e-8, -1e-6};
        for (int pass = 0; pass < 3 && best_ear < 0; ++pass) {
            double eps = tolerances[pass];
            for (size_t i = 0; i < m; ++i) {
                int i_prev = idx[(i + m - 1) % m];
                int i_curr = idx[i];
                int i_next = idx[(i + 1) % m];
                const Vec2& a = poly[i_prev];
                const Vec2& b = poly[i_curr];
                const Vec2& c = poly[i_next];

                double cr = cross(a, b, c);
                if (cr <= (pass == 0 ? 1e-11 : (pass == 1 ? 1e-13 : -1e-9))) continue;

                bool contains_other = false;
                for (size_t j = 0; j < m; ++j) {
                    int iv = idx[j];
                    if (iv == i_prev || iv == i_curr || iv == i_next) continue;
                    const Vec2& p = poly[iv];
                    // Skip vertices coincident with triangle corners
                    if (dist2(p, a) < 1e-20 || dist2(p, b) < 1e-20 || dist2(p, c) < 1e-20) continue;
                    if (point_in_triangle_inclusive(p, a, b, c, std::max(0.0, eps))) {
                        contains_other = true;
                        break;
                    }
                }
                if (!contains_other) {
                    // Prefer well-shaped ears (high area / perimeter^2) to reduce slivers
                    double l1 = dist(a, b);
                    double l2 = dist(b, c);
                    double l3 = dist(c, a);
                    double per = l1 + l2 + l3;
                    double quality = (per > 1e-12) ? (cr / (per * per)) : 0.0;
                    if (quality > best_score) {
                        best_score = quality;
                        best_ear = static_cast<int>(i);
                    }
                }
            }
        }

        if (best_ear < 0) {
            // Ultimate fallback: pick the vertex with largest positive cross product
            double best_cr = -std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < m; ++i) {
                double cr = cross(poly[idx[(i + m - 1) % m]], poly[idx[i]], poly[idx[(i + 1) % m]]);
                if (cr > best_cr) {
                    best_cr = cr;
                    best_ear = static_cast<int>(i);
                }
            }
            if (best_ear < 0) best_ear = 0;
        }

        int i_prev = idx[(best_ear + m - 1) % m];
        int i_curr = idx[best_ear];
        int i_next = idx[(best_ear + 1) % m];
        if (std::abs(cross(poly[i_prev], poly[i_curr], poly[i_next])) > 1e-13) {
            tris.push_back({i_prev, i_curr, i_next});
        }
        idx.erase(idx.begin() + best_ear);
    }

    if (idx.size() == 3) {
        if (std::abs(cross(poly[idx[0]], poly[idx[1]], poly[idx[2]])) > 1e-13) {
            tris.push_back({idx[0], idx[1], idx[2]});
        }
    }
    return tris;
}

// Attempt to merge two CCW convex polygons (vertex index lists) sharing an opposite directed edge.
bool try_merge_convex(const std::vector<Vec2>& poly,
                      const std::vector<int>& a,
                      const std::vector<int>& b,
                      std::vector<int>& merged_out) {
    const size_t na = a.size();
    const size_t nb = b.size();
    for (size_t i = 0; i < na; ++i) {
        int u = a[i];
        int v = a[(i + 1) % na];
        for (size_t j = 0; j < nb; ++j) {
            if (b[j] == v && b[(j + 1) % nb] == u) {
                // Shared diagonal: (u -> v) in a, (v -> u) in b.
                // Check convexity at the two merged corners (u and v):
                int a_prev = a[(i + na - 1) % na];
                int a_next2 = a[(i + 2) % na];
                int b_prev = b[(j + nb - 1) % nb];
                int b_next2 = b[(j + 2) % nb];

                // Corner at u: a_prev -> u -> b_next2 must be CCW (>= -tol)
                // Corner at v: b_prev -> v -> a_next2 must be CCW (>= -tol)
                double c_u = cross(poly[a_prev], poly[u], poly[b_next2]);
                double c_v = cross(poly[b_prev], poly[v], poly[a_next2]);
                if (c_u < -1e-10 || c_v < -1e-10) {
                    return false;
                }

                // Construct merged CCW cycle:
                // Start at v (= b[j]), walk a from (i+1) around to i (ending at u),
                // then walk b from (j+2) around to (j-1) (stopping before v).
                merged_out.clear();
                merged_out.reserve(na + nb - 2);
                for (size_t k = 1; k <= na; ++k) {
                    int idx_v = a[(i + k) % na];
                    // If strictly collinear at u, still keep or skip cleanly
                    merged_out.push_back(idx_v);
                }
                // Now merged_out ends at u (= a[i]) and starts at v (= a[i+1]).
                for (size_t k = 2; k < nb; ++k) {
                    merged_out.push_back(b[(j + k) % nb]);
                }

                // Remove any strictly collinear vertices created by the merge
                std::vector<Vec2> pts;
                pts.reserve(merged_out.size());
                for (int id : merged_out) pts.push_back(poly[id]);
                if (!is_convex_ccw(pts, 1e-9)) {
                    return false;
                }
                return true;
            }
        }
    }
    return false;
}

int build_bvh_recursive(const std::vector<ConvexPart>& parts,
                        std::vector<int>& order,
                        int lo, int hi,
                        std::vector<BVHNode>& nodes) {
    int node_idx = static_cast<int>(nodes.size());
    nodes.emplace_back();

    AABB box;
    for (int i = lo; i < hi; ++i) {
        box.expand(parts[order[i]].local_aabb);
    }
    nodes[node_idx].bounds = box;

    int count = hi - lo;
    if (count == 1) {
        nodes[node_idx].part_index = order[lo];
        return node_idx;
    }

    int axis = (box.width() >= box.height()) ? 0 : 1;
    int mid = lo + count / 2;
    std::nth_element(order.begin() + lo, order.begin() + mid, order.begin() + hi,
                     [&](int a, int b) {
                         return axis == 0 ? (parts[a].centroid.x < parts[b].centroid.x)
                                          : (parts[a].centroid.y < parts[b].centroid.y);
                     });

    int left = build_bvh_recursive(parts, order, lo, mid, nodes);
    int right = build_bvh_recursive(parts, order, mid, hi, nodes);
    nodes[node_idx].left = left;
    nodes[node_idx].right = right;
    return node_idx;
}

} // namespace

std::vector<ConvexPart> decompose_convex_ccw(const std::vector<Vec2>& clean_ccw) {
    std::vector<ConvexPart> result;
    if (clean_ccw.size() < 3) return result;

    // Fast path: already convex!
    if (is_convex_ccw(clean_ccw, 1e-10)) {
        result.push_back(make_convex_part(clean_ccw));
        return result;
    }

    // Step 1: Ear-clip triangulation
    auto polys = ear_clip_triangulate(clean_ccw);
    if (polys.empty()) {
        // Should never happen for valid simple polygon; fallback to convex hull
        result.push_back(make_convex_part(convex_hull_ccw(clean_ccw)));
        return result;
    }

    // Step 2: Hertel-Mehlhorn greedy convex merging
    // Cap max vertices per merged convex part at ~24 so GJK/SAT stay super fast
    constexpr size_t kMaxPartVerts = 24;
    bool merged_any = true;
    while (merged_any) {
        merged_any = false;
        for (size_t i = 0; i < polys.size(); ++i) {
            if (polys[i].empty() || polys[i].size() >= kMaxPartVerts) continue;
            for (size_t j = i + 1; j < polys.size(); ++j) {
                if (polys[j].empty()) continue;
                if (polys[i].size() + polys[j].size() - 2 > kMaxPartVerts) continue;
                std::vector<int> merged;
                if (try_merge_convex(clean_ccw, polys[i], polys[j], merged)) {
                    polys[i] = std::move(merged);
                    polys[j].clear();
                    merged_any = true;
                    break;
                }
            }
        }
    }

    // Build final ConvexPart list
    for (const auto& idx_list : polys) {
        if (idx_list.size() < 3) continue;
        std::vector<Vec2> pts;
        pts.reserve(idx_list.size());
        for (int id : idx_list) pts.push_back(clean_ccw[id]);
        pts = clean_collinear_vertices(pts, 1e-11);
        if (pts.size() >= 3 && polygon_area(pts) > 1e-12) {
            if (polygon_signed_area(pts) < 0.0) {
                std::reverse(pts.begin(), pts.end());
            }
            result.push_back(make_convex_part(pts));
        }
    }

    if (result.empty()) {
        result.push_back(make_convex_part(convex_hull_ccw(clean_ccw)));
    }
    return result;
}

std::vector<BVHNode> build_part_bvh(const std::vector<ConvexPart>& parts) {
    std::vector<BVHNode> nodes;
    if (parts.empty()) return nodes;
    nodes.reserve(parts.size() * 2);
    std::vector<int> order(parts.size());
    std::iota(order.begin(), order.end(), 0);
    build_bvh_recursive(parts, order, 0, static_cast<int>(parts.size()), nodes);
    return nodes;
}

} // namespace nesting::geom
