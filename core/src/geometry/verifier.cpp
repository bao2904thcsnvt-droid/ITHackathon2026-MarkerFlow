#include "geometry/verifier.hpp"
#include "core/json_io.hpp"
#include "geometry/polygon.hpp"
#include "geometry/spatial_grid.hpp"
#include "geometry/vec2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <sstream>

namespace nesting {

namespace {

// Procrustes best rigid 2D fit (no reflection!) matching the competition checker:
// average centroid + complex optimal rotation angle.
double compute_rigid_transform_error(const std::vector<Vec2>& orig,
                                     const std::vector<Vec2>& placed,
                                     double* out_theta = nullptr) {
    const size_t n = orig.size();
    if (n != placed.size() || n == 0) return 1e9;

    Vec2 c_orig{0.0, 0.0};
    Vec2 c_placed{0.0, 0.0};
    for (size_t i = 0; i < n; ++i) {
        c_orig += orig[i];
        c_placed += placed[i];
    }
    c_orig = c_orig / static_cast<double>(n);
    c_placed = c_placed / static_cast<double>(n);

    // Complex sum: sum (placed_i - c_placed) * conj(orig_i - c_orig)
    // Optimal rigid rotation angle theta = atan2(im, re), giving (cos_t, sin_t) = (re, im) / hypot(re, im).
    // Works identically for symmetric pieces and polygons with collinear vertices because vertex
    // indices match 1-to-1 and sum(||u_i||^2) > 0 for every non-degenerate polygon.
    double re = 0.0;
    double im = 0.0;
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(placed[i].x) || !std::isfinite(placed[i].y)) return 1e9;
        Vec2 u = orig[i] - c_orig;
        Vec2 v = placed[i] - c_placed;
        re += u.x * v.x + u.y * v.y;
        im += u.x * v.y - u.y * v.x;
    }
    double mag = std::hypot(re, im);
    double theta = (mag > 1e-18) ? std::atan2(im, re) : 0.0;
    if (out_theta) *out_theta = normalize_angle(theta);
    double cos_t = std::cos(theta);
    double sin_t = std::sin(theta);

    double max_err = 0.0;
    for (size_t i = 0; i < n; ++i) {
        Vec2 u = orig[i] - c_orig;
        Vec2 fit{
            c_placed.x + u.x * cos_t - u.y * sin_t,
            c_placed.y + u.x * sin_t + u.y * cos_t
        };
        double err = geom::dist(fit, placed[i]);
        if (err > max_err) max_err = err;
    }
    return max_err;
}

} // namespace

VerificationReport verify_solution_exact(const ProblemSpec& spec,
                                         const std::vector<PieceModel>& models,
                                         const Solution& sol,
                                         double required_clearance,
                                         bool simulate_round_10,
                                         const RotationPolicy* rotation_policy) {
    VerificationReport rep;
    rep.n_sets = sol.n_sets;

    if (sol.n_sets == 0) {
        if (!sol.items.empty()) {
            rep.error_message = "n_sets == 0 but placements is non-empty";
            return rep;
        }
        rep.valid = true;
        rep.min_pair_distance = std::numeric_limits<double>::infinity();
        return rep;
    }

    const int num_types = static_cast<int>(spec.pieces.size());
    std::map<int, std::vector<int>> set_counts;

    struct RoundedObj {
        int piece_type = 0;
        ShapeKind kind = ShapeKind::Polygon;
        std::vector<Vec2> verts; // exact rounded vertices for Polygon
        Vec2 center;             // exact rounded center for Circle
        double radius = 0.0;
        AABB aabb;
    };

    std::vector<RoundedObj> objs;
    objs.reserve(sol.items.size());

    constexpr double kRigidEps = 1e-6;
    constexpr double kBoundEps = 1e-6;
    constexpr double kDistEps = 1e-6;

    for (size_t idx = 0; idx < sol.items.size(); ++idx) {
        const auto& item = sol.items[idx];
        if (item.piece_type < 0 || item.piece_type >= num_types) {
            rep.error_message = "Invalid piece_type index";
            return rep;
        }
        auto& counts = set_counts[item.set_id];
        if (counts.empty()) counts.assign(num_types, 0);
        counts[item.piece_type]++;

        const auto& model = models[item.piece_type];
        const auto& raw = spec.pieces[item.piece_type];

        RoundedObj obj;
        obj.piece_type = item.piece_type;
        obj.kind = model.kind;

        if (model.kind == ShapeKind::Circle) {
            obj.radius = model.radius;
            obj.center = simulate_round_10
                             ? Vec2{round_10(item.pose.x), round_10(item.pose.y)}
                             : Vec2{item.pose.x, item.pose.y};
            if (!std::isfinite(obj.center.x) || !std::isfinite(obj.center.y)) {
                rep.error_message = "Non-finite circle center for piece " + raw.id;
                return rep;
            }
            obj.aabb = {obj.center.x - obj.radius, obj.center.y - obj.radius,
                        obj.center.x + obj.radius, obj.center.y + obj.radius};
        } else {
            obj.verts = model.world_orig_vertices(item.pose);
            if (obj.verts.size() != raw.vertices.size()) {
                rep.error_message = "Vertex count mismatch for piece " + raw.id;
                return rep;
            }
            if (simulate_round_10) {
                for (auto& v : obj.verts) {
                    v.x = round_10(v.x);
                    v.y = round_10(v.y);
                }
            }
            for (const auto& v : obj.verts) obj.aabb.expand(v);

            // Explicit orientation guard: forbid reflection/flipping!
            double orig_sa = geom::polygon_signed_area(raw.vertices);
            double placed_sa = geom::polygon_signed_area(obj.verts);
            if (orig_sa * placed_sa <= 0.0) {
                rep.error_message = "Orientation mismatch (reflection/degenerate) on piece " + raw.id;
                return rep;
            }

            double fitted_theta = 0.0;
            double rigid_err = compute_rigid_transform_error(raw.vertices, obj.verts, &fitted_theta);
            if (rigid_err > rep.max_rigid_error) rep.max_rigid_error = rigid_err;
            if (rigid_err > kRigidEps) {
                std::ostringstream oss;
                oss << "Rigid transform error " << rigid_err << " > " << kRigidEps
                    << " on piece " << raw.id << " set " << item.set_id;
                rep.error_message = oss.str();
                return rep;
            }
            if (rotation_policy != nullptr && !rotation_policy->is_continuous() &&
                !rotation_policy->is_allowed(fitted_theta)) {
                std::ostringstream oss;
                oss << "Disallowed rotation angle " << (fitted_theta * 180.0 / kPi)
                    << " deg on piece " << raw.id << " set " << item.set_id;
                rep.error_message = oss.str();
                return rep;
            }
        }

        // Boundary check: strictly within [-eps, L+eps] x [-eps, W+eps]
        double bv = 0.0;
        bv = std::max(bv, -obj.aabb.min_x);
        bv = std::max(bv, obj.aabb.max_x - spec.L);
        bv = std::max(bv, -obj.aabb.min_y);
        bv = std::max(bv, obj.aabb.max_y - spec.W);
        if (bv > rep.max_boundary_violation) rep.max_boundary_violation = bv;
        if (bv > kBoundEps) {
            std::ostringstream oss;
            oss << "Boundary violation " << bv << " on item " << idx
                << " (piece " << raw.id << ", set " << item.set_id << ")";
            rep.error_message = oss.str();
            return rep;
        }

        objs.push_back(std::move(obj));
    }

    // Verify complete sets with strictly contiguous set_id = 1..n
    if (static_cast<int>(set_counts.size()) != sol.n_sets) {
        rep.error_message = "Distinct set_id count != sol.n_sets";
        return rep;
    }
    int expected_sid = 1;
    for (const auto& [sid, counts] : set_counts) {
        if (sid != expected_sid) {
            std::ostringstream oss;
            oss << "Non-contiguous set_id: expected " << expected_sid << ", got " << sid;
            rep.error_message = oss.str();
            return rep;
        }
        ++expected_sid;
        for (int t = 0; t < num_types; ++t) {
            if (counts[t] != spec.pieces[t].quantity) {
                std::ostringstream oss;
                oss << "Incomplete set " << sid << " for piece " << spec.pieces[t].id
                    << ": got " << counts[t] << ", expected " << spec.pieces[t].quantity;
                rep.error_message = oss.str();
                return rep;
            }
        }
    }

    // Verify exact pairwise Euclidean distances using spatial grid broad-phase + raw exact distance
    double cell_sz = std::max(50.0, std::min(spec.L, spec.W) / 10.0);
    geom::SpatialGrid grid;
    grid.init(spec.L + 10.0, spec.W + 10.0, cell_sz, static_cast<int>(objs.size()));
    for (int i = 0; i < static_cast<int>(objs.size()); ++i) {
        grid.insert(i, objs[i].aabb);
    }

    std::vector<int> neighbors;
    const double query_pad = required_clearance + 1.0;
    for (int i = 0; i < static_cast<int>(objs.size()); ++i) {
        grid.query(objs[i].aabb, query_pad, neighbors, i);
        for (int j : neighbors) {
            if (j <= i) continue;
            if (!objs[i].aabb.overlaps_inclusive(objs[j].aabb, query_pad)) continue;

            double d = 0.0;
            if (objs[i].kind == ShapeKind::Circle && objs[j].kind == ShapeKind::Circle) {
                d = geom::dist(objs[i].center, objs[j].center) - (objs[i].radius + objs[j].radius);
                if (d < 0.0) d = 0.0;
            } else if (objs[i].kind == ShapeKind::Polygon && objs[j].kind == ShapeKind::Circle) {
                d = geom::exact_polygon_circle_distance(objs[i].verts, objs[j].center, objs[j].radius);
            } else if (objs[i].kind == ShapeKind::Circle && objs[j].kind == ShapeKind::Polygon) {
                d = geom::exact_polygon_circle_distance(objs[j].verts, objs[i].center, objs[i].radius);
            } else {
                d = geom::exact_polygon_polygon_distance(objs[i].verts, objs[j].verts);
            }

            if (d < rep.min_pair_distance) rep.min_pair_distance = d;
            if (d < required_clearance - kDistEps) {
                std::ostringstream oss;
                oss << "Clearance violation between item " << i << " and " << j
                    << ": exact distance = " << d << " < " << required_clearance;
                rep.error_message = oss.str();
                return rep;
            }
        }
    }

    rep.valid = true;
    return rep;
}

} // namespace nesting
