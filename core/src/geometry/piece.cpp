#include "geometry/piece.hpp"
#include "geometry/collision.hpp"
#include "geometry/vec2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace nesting {

namespace {

void add_unique_angle(std::vector<double>& angles, double a, double min_sep = 0.03) {
    a = normalize_angle(a);
    for (double ex : angles) {
        double diff = std::abs(a - ex);
        diff = std::min(diff, kTwoPi - diff);
        if (diff < min_sep) return;
    }
    angles.push_back(a);
}

} // namespace

std::vector<Vec2> PieceModel::world_orig_vertices(const Pose& pose) const {
    std::vector<Vec2> out;
    if (kind == ShapeKind::Circle) return out;
    out.resize(local_orig_verts.size());
    const double c = std::cos(pose.theta);
    const double s = std::sin(pose.theta);
    for (size_t i = 0; i < local_orig_verts.size(); ++i) {
        const Vec2& v = local_orig_verts[i];
        out[i] = {pose.x + v.x * c - v.y * s, pose.y + v.x * s + v.y * c};
    }
    return out;
}

AABB PieceModel::rotated_local_aabb(double theta) const {
    AABB box;
    if (kind == ShapeKind::Circle) {
        box.min_x = -radius;
        box.max_x = radius;
        box.min_y = -radius;
        box.max_y = radius;
        return box;
    }
    const double c = std::cos(theta);
    const double s = std::sin(theta);
    const auto& pts = local_hull_ccw.empty() ? local_orig_verts : local_hull_ccw;
    for (const auto& v : pts) {
        box.expand(Vec2{v.x * c - v.y * s, v.x * s + v.y * c});
    }
    return box;
}

AABB PieceModel::world_aabb(const Pose& pose) const {
    AABB b = rotated_local_aabb(pose.theta);
    b.min_x += pose.x;
    b.max_x += pose.x;
    b.min_y += pose.y;
    b.max_y += pose.y;
    return b;
}

void TransformedPiece::update(const PieceModel& model, const Pose& new_pose) {
    piece_type = model.type_id;
    pose = new_pose;
    pose.theta = normalize_angle(pose.theta);

    if (model.kind == ShapeKind::Circle) {
        cos_t = 1.0;
        sin_t = 0.0;
        aabb.min_x = pose.x - model.radius;
        aabb.max_x = pose.x + model.radius;
        aabb.min_y = pose.y - model.radius;
        aabb.max_y = pose.y + model.radius;
        hull.verts.clear();
        parts.clear();
        return;
    }

    cos_t = std::cos(pose.theta);
    sin_t = std::sin(pose.theta);
    aabb = AABB{};

    const size_t np = model.parts.size();
    parts.resize(np);
    for (size_t p = 0; p < np; ++p) {
        const auto& src = model.parts[p];
        auto& dst = parts[p];
        dst.radius = src.radius;
        dst.centroid = {
            pose.x + src.centroid.x * cos_t - src.centroid.y * sin_t,
            pose.y + src.centroid.x * sin_t + src.centroid.y * cos_t
        };
        dst.verts.resize(src.verts.size());
        dst.aabb = AABB{};
        for (size_t i = 0; i < src.verts.size(); ++i) {
            const Vec2& v = src.verts[i];
            Vec2 w{pose.x + v.x * cos_t - v.y * sin_t,
                   pose.y + v.x * sin_t + v.y * cos_t};
            dst.verts[i] = w;
            dst.aabb.expand(w);
        }
        aabb.expand(dst.aabb);
    }

    // Update transformed convex hull for fast 1-GJK reject on multi-part concave polygons
    if (np > 1 && !model.local_hull_ccw.empty()) {
        hull.centroid = {pose.x, pose.y};
        hull.radius = model.bound_radius;
        hull.aabb = aabb;
        hull.verts.resize(model.local_hull_ccw.size());
        for (size_t i = 0; i < model.local_hull_ccw.size(); ++i) {
            const Vec2& v = model.local_hull_ccw[i];
            hull.verts[i] = {pose.x + v.x * cos_t - v.y * sin_t,
                             pose.y + v.x * sin_t + v.y * cos_t};
        }
    } else if (np == 1) {
        hull.verts.clear(); // single convex part: parts[0] IS the hull!
    }
}

void TransformedPiece::copy_and_translate_from(const TransformedPiece& base_rot, double dx, double dy) {
    piece_type = base_rot.piece_type;
    set_id = base_rot.set_id;
    pose = {base_rot.pose.x + dx, base_rot.pose.y + dy, base_rot.pose.theta};
    cos_t = base_rot.cos_t;
    sin_t = base_rot.sin_t;
    aabb = {base_rot.aabb.min_x + dx, base_rot.aabb.min_y + dy,
            base_rot.aabb.max_x + dx, base_rot.aabb.max_y + dy};

    if (!base_rot.hull.verts.empty()) {
        hull.centroid = {base_rot.hull.centroid.x + dx, base_rot.hull.centroid.y + dy};
        hull.radius = base_rot.hull.radius;
        hull.aabb = aabb;
        hull.verts.resize(base_rot.hull.verts.size());
        for (size_t i = 0; i < base_rot.hull.verts.size(); ++i) {
            hull.verts[i] = {base_rot.hull.verts[i].x + dx, base_rot.hull.verts[i].y + dy};
        }
    } else {
        hull.verts.clear();
    }

    const size_t np = base_rot.parts.size();
    parts.resize(np);
    for (size_t p = 0; p < np; ++p) {
        const auto& src = base_rot.parts[p];
        auto& dst = parts[p];
        dst.centroid = {src.centroid.x + dx, src.centroid.y + dy};
        dst.radius = src.radius;
        dst.aabb = {src.aabb.min_x + dx, src.aabb.min_y + dy,
                    src.aabb.max_x + dx, src.aabb.max_y + dy};
        dst.verts.resize(src.verts.size());
        for (size_t i = 0; i < src.verts.size(); ++i) {
            dst.verts[i] = {src.verts[i].x + dx, src.verts[i].y + dy};
        }
    }
}

void TransformedPiece::translate(double dx, double dy) {
    pose.x += dx;
    pose.y += dy;
    aabb.min_x += dx;
    aabb.max_x += dx;
    aabb.min_y += dy;
    aabb.max_y += dy;
    if (!hull.verts.empty()) {
        hull.centroid.x += dx;
        hull.centroid.y += dy;
        hull.aabb = aabb;
        for (auto& v : hull.verts) {
            v.x += dx;
            v.y += dy;
        }
    }
    for (auto& p : parts) {
        p.centroid.x += dx;
        p.centroid.y += dy;
        p.aabb.min_x += dx;
        p.aabb.max_x += dx;
        p.aabb.min_y += dy;
        p.aabb.max_y += dy;
        for (auto& v : p.verts) {
            v.x += dx;
            v.y += dy;
        }
    }
}

PieceModel build_piece_model(int type_id, const RawPieceSpec& raw, bool ortho90) {
    PieceModel m;
    m.type_id = type_id;
    m.id = raw.id;
    m.quantity = raw.quantity;
    m.kind = raw.kind;

    if (raw.kind == ShapeKind::Circle) {
        m.radius = raw.radius;
        m.orig_origin = {0.0, 0.0};
        m.area = kPi * raw.radius * raw.radius;
        m.perimeter = 2.0 * kPi * raw.radius;
        m.hull_area = m.area;
        m.solidity = 1.0;
        m.is_concave = false;
        m.bound_radius = raw.radius;
        m.obb = {0.0, 2.0 * raw.radius, 2.0 * raw.radius, 4.0 * raw.radius * raw.radius};
        m.fast_angles = {0.0};
        m.medium_angles = {0.0};
        m.fine_angles = {0.0};
        return m;
    }

    m.orig_verts = raw.vertices;
    m.orig_origin = geom::polygon_centroid(m.orig_verts);
    m.local_orig_verts.reserve(m.orig_verts.size());
    for (const auto& v : m.orig_verts) {
        m.local_orig_verts.push_back(v - m.orig_origin);
    }

    std::vector<Vec2> ccw = m.local_orig_verts;
    if (geom::polygon_signed_area(ccw) < 0.0) {
        std::reverse(ccw.begin(), ccw.end());
    }
    m.local_clean_ccw = geom::clean_collinear_vertices(ccw, 1e-11);
    if (m.local_clean_ccw.size() < 3) {
        m.local_clean_ccw = ccw;
    }

    m.area = geom::polygon_area(m.local_orig_verts);
    m.perimeter = geom::polygon_perimeter(m.local_orig_verts);
    m.local_hull_ccw = geom::convex_hull_ccw(m.local_clean_ccw);
    m.hull_area = geom::polygon_area(m.local_hull_ccw);
    m.solidity = (m.hull_area > 1e-9) ? std::min(1.0, m.area / m.hull_area) : 1.0;
    m.is_concave = !geom::is_convex_ccw(m.local_clean_ccw, 1e-9);

    double max_r2 = 0.0;
    for (const auto& v : m.local_orig_verts) {
        double r2 = v.norm2();
        if (r2 > max_r2) max_r2 = r2;
    }
    m.bound_radius = std::sqrt(max_r2);
    m.obb = geom::compute_min_area_obb(m.local_hull_ccw);

    // Conservative reflex-only simplification collapses micro-chord curved reflex seams
    // (<= 0.35 mm depth, <= 0.8% of piece minor dimension) while preserving P_orig <= P_simp <= Hull
    // with ZERO AABB growth and preserving all deep concave pockets!
    double simp_dev = std::min(0.35, 0.008 * std::min(m.obb.width, m.obb.height));
    std::vector<Vec2> decomp_poly =
        (m.local_clean_ccw.size() >= 12 && simp_dev >= 0.05)
            ? geom::simplify_outer_reflex_ccw(m.local_clean_ccw, simp_dev)
            : m.local_clean_ccw;
    m.parts = geom::decompose_convex_ccw(decomp_poly);
    m.local_bvh = geom::build_part_bvh(m.parts);
    if (m.is_concave) {
        m.pockets = geom::detect_concave_pockets(m.local_clean_ccw, m.local_hull_ccw);
    }

    // Build smart prioritized orientations:
    if (ortho90) {
        // Strictly orthogonal {0, 90, 180, 270} deg (grain-safe / BTC demo compatible)
        m.fast_angles = {0.0, kPi, kPi * 0.5, kPi * 1.5};
        m.medium_angles = m.fast_angles;
        m.fine_angles = m.fast_angles;
        return m;
    }
    // 1) OBB axes (0, 180, 90, 270 relative to OBB)
    add_unique_angle(m.fast_angles, m.obb.angle, 0.02);
    add_unique_angle(m.fast_angles, m.obb.angle + kPi, 0.02);
    add_unique_angle(m.fast_angles, m.obb.angle + kPi * 0.5, 0.02);
    add_unique_angle(m.fast_angles, m.obb.angle + kPi * 1.5, 0.02);
    add_unique_angle(m.fast_angles, 0.0, 0.04);
    add_unique_angle(m.fast_angles, kPi, 0.04);

    // Collect top longest edges of convex hull (great for flush edge-to-edge mating!)
    struct EdgeAng { double len; double ang; };
    std::vector<EdgeAng> hull_edges;
    for (size_t i = 0; i < m.local_hull_ccw.size(); ++i) {
        Vec2 e = m.local_hull_ccw[(i + 1) % m.local_hull_ccw.size()] - m.local_hull_ccw[i];
        double len = e.norm();
        if (len > 1e-6) {
            hull_edges.push_back({len, normalize_angle(-std::atan2(e.y, e.x))});
        }
    }
    std::sort(hull_edges.begin(), hull_edges.end(),
              [](const EdgeAng& a, const EdgeAng& b) { return a.len > b.len; });

    m.medium_angles = m.fast_angles;
    for (size_t i = 0; i < std::min<size_t>(4, hull_edges.size()); ++i) {
        add_unique_angle(m.medium_angles, hull_edges[i].ang, 0.05);
        add_unique_angle(m.medium_angles, hull_edges[i].ang + kPi, 0.05);
    }
    // Add 8 uniform orientations around the clock
    for (int k = 0; k < 8; ++k) {
        add_unique_angle(m.medium_angles, m.obb.angle + k * (kTwoPi / 8.0), 0.08);
    }

    m.fine_angles = m.medium_angles;
    for (int k = 0; k < 24; ++k) {
        add_unique_angle(m.fine_angles, m.obb.angle + k * (kTwoPi / 24.0), 0.05);
    }

    return m;
}

MatedPairModel build_mated_pair_model(const PieceModel& model, double g_safe, bool ortho90) {
    MatedPairModel mp;
    mp.source_type = model.type_id;
    mp.single_fill = (model.obb.area > 1e-9) ? (model.area / model.obb.area) : 1.0;

    // Only attempt mating for polygons that aren't already near-perfect rectangles (< 94% fill)
    if (model.kind != ShapeKind::Polygon || mp.single_fill > 0.945 || model.parts.empty()) {
        return mp;
    }

    // Use a slightly padded internal clearance so the rigid pair stays strictly safe even after rotations
    const double g_pair = g_safe + 0.02;

    TransformedPiece tpA;
    tpA.update(model, {0.0, 0.0, 0.0});

    // Candidate relative angles: strictly {180, 0, 90, 270} in ortho90 mode, or 12 angles in free mode
    const double rel_angles_all[12] = {
        kPi, 0.0, kPi * 0.5, kPi * 1.5,
        kPi + 0.15, kPi - 0.15, kPi + 0.30, kPi - 0.30,
        kPi + 0.50, kPi - 0.50, 0.25, -0.25
    };
    const int rel_count = ortho90 ? 4 : 12;

    double best_obb_area = std::numeric_limits<double>::infinity();
    Pose best_pose_b{};
    bool found = false;

    const double r_max = 2.0 * model.bound_radius + g_pair + 2.0;
    const auto& hull_pts = model.local_hull_ccw;
    std::vector<Vec2> combined_pts;
    combined_pts.reserve(hull_pts.size() * 2);

    TransformedPiece tpB_base;
    TransformedPiece tpB;

    for (int ri = 0; ri < rel_count; ++ri) {
        const double dtheta = rel_angles_all[ri];
        tpB_base.update(model, {0.0, 0.0, dtheta});
        const double ct = std::cos(dtheta);
        const double st = std::sin(dtheta);

        // Approach along 16 directions around copy A, scan inward from r_max to catch concave interlocks!
        for (int dir_i = 0; dir_i < 16; ++dir_i) {
            double phi = dir_i * (kTwoPi / 16.0);
            double ux = std::cos(phi);
            double uy = std::sin(phi);

            // Step inward from guaranteed-free r_max until first collision
            double hi = r_max;
            double lo = 0.0;
            bool hit = false;
            constexpr int kScanSteps = 20;
            for (int s = 1; s <= kScanSteps; ++s) {
                double r = r_max * (1.0 - static_cast<double>(s) / static_cast<double>(kScanSteps));
                tpB.copy_and_translate_from(tpB_base, ux * r, uy * r);
                if (geom::pieces_collide_fast(tpA, model, tpB, model, g_pair)) {
                    lo = r;
                    hi = r_max * (1.0 - static_cast<double>(s - 1) / static_cast<double>(kScanSteps));
                    hit = true;
                    break;
                }
            }
            if (!hit) continue;

            // Binary search exact contact distance along ray
            for (int it = 0; it < 12 && hi - lo > 0.05; ++it) {
                double mid = 0.5 * (lo + hi);
                tpB.copy_and_translate_from(tpB_base, ux * mid, uy * mid);
                if (geom::pieces_collide_fast(tpA, model, tpB, model, g_pair)) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }

            double bx = ux * hi;
            double by = uy * hi;

            // Evaluate combined convex hull OBB area!
            combined_pts.clear();
            for (const auto& v : hull_pts) combined_pts.push_back(v);
            for (const auto& v : hull_pts) {
                combined_pts.push_back({bx + v.x * ct - v.y * st, by + v.x * st + v.y * ct});
            }
            auto ch = geom::convex_hull_ccw(combined_pts);
            auto obb = geom::compute_min_area_obb(ch);
            if (obb.area < best_obb_area) {
                best_obb_area = obb.area;
                best_pose_b = {bx, by, normalize_angle(dtheta)};
                found = true;
            }
        }
    }

    if (!found || best_obb_area <= 1e-9) return mp;

    // Fine tangential & radial local refinement around best_pose_b to squeeze even tighter!
    {
        tpB_base.update(model, {0.0, 0.0, best_pose_b.theta});
        const double ct = std::cos(best_pose_b.theta);
        const double st = std::sin(best_pose_b.theta);
        double step = std::max(4.0, model.bound_radius * 0.08);
        for (int pass = 0; pass < 6; ++pass) {
            bool improved = false;
            static constexpr double kDx[8] = {1, -1, 0, 0, 0.7071, -0.7071, 0.7071, -0.7071};
            static constexpr double kDy[8] = {0, 0, 1, -1, 0.7071, 0.7071, -0.7071, -0.7071};
            for (int d = 0; d < 8; ++d) {
                double nx = best_pose_b.x + kDx[d] * step;
                double ny = best_pose_b.y + kDy[d] * step;
                tpB.copy_and_translate_from(tpB_base, nx, ny);
                if (geom::pieces_collide_fast(tpA, model, tpB, model, g_pair)) continue;

                combined_pts.clear();
                for (const auto& v : hull_pts) combined_pts.push_back(v);
                for (const auto& v : hull_pts) {
                    combined_pts.push_back({nx + v.x * ct - v.y * st, ny + v.x * st + v.y * ct});
                }
                auto ch = geom::convex_hull_ccw(combined_pts);
                auto obb = geom::compute_min_area_obb(ch);
                if (obb.area < best_obb_area - 1.0) {
                    best_obb_area = obb.area;
                    best_pose_b.x = nx;
                    best_pose_b.y = ny;
                    improved = true;
                }
            }
            if (!improved) step *= 0.45;
        }
    }

    mp.pair_fill = (2.0 * model.area) / best_obb_area;
    if (mp.pair_fill <= mp.single_fill + 0.025) {
        return mp; // Not enough gain to justify pairing
    }

    // Build virtual PieceModel representing the exact union A U B centered at pair midpoint!
    Vec2 center{0.5 * best_pose_b.x, 0.5 * best_pose_b.y};
    mp.rel_pose_a = {-center.x, -center.y, 0.0};
    mp.rel_pose_b = {best_pose_b.x - center.x, best_pose_b.y - center.y, best_pose_b.theta};

    PieceModel pm;
    pm.type_id = model.type_id;
    pm.id = model.id + "_pair";
    pm.quantity = 1;
    pm.kind = ShapeKind::Polygon;
    pm.area = 2.0 * model.area;
    pm.perimeter = 2.0 * model.perimeter;

    // Combine convex parts of A and B in pair local coordinates
    TransformedPiece wA, wB;
    wA.update(model, mp.rel_pose_a);
    wB.update(model, mp.rel_pose_b);

    pm.parts.reserve(wA.parts.size() + wB.parts.size());
    std::vector<Vec2> all_pts;
    auto push_parts = [&](const TransformedPiece& tp) {
        for (const auto& wp : tp.parts) {
            geom::ConvexPart cp;
            cp.verts = wp.verts;
            cp.centroid = wp.centroid;
            cp.radius = wp.radius;
            cp.local_aabb = wp.aabb;
            for (const auto& v : wp.verts) all_pts.push_back(v);
            pm.parts.push_back(std::move(cp));
        }
    };
    push_parts(wA);
    push_parts(wB);

    pm.local_hull_ccw = geom::convex_hull_ccw(all_pts);
    pm.hull_area = geom::polygon_area(pm.local_hull_ccw);
    pm.solidity = (pm.hull_area > 1e-9) ? std::min(1.0, pm.area / pm.hull_area) : 1.0;
    pm.is_concave = true;

    double max_r2 = 0.0;
    for (const auto& v : pm.local_hull_ccw) {
        max_r2 = std::max(max_r2, v.norm2());
    }
    pm.bound_radius = std::sqrt(max_r2);
    pm.obb = geom::compute_min_area_obb(pm.local_hull_ccw);

    if (ortho90) {
        // Every piece in the pair has angle in {0, 90, 180, 270}; rotating the pair by multiples of 90 preserves that!
        pm.fast_angles = {0.0, kPi, kPi * 0.5, kPi * 1.5};
        pm.medium_angles = pm.fast_angles;
        pm.fine_angles = pm.fast_angles;
    } else {
        add_unique_angle(pm.fast_angles, pm.obb.angle, 0.02);
        add_unique_angle(pm.fast_angles, pm.obb.angle + kPi, 0.02);
        add_unique_angle(pm.fast_angles, pm.obb.angle + kPi * 0.5, 0.02);
        add_unique_angle(pm.fast_angles, pm.obb.angle + kPi * 1.5, 0.02);

        // Also include top 2 longest convex-hull edge angles (lets mated parallelograms shingle flush!)
        struct PairEdge { double len; double ang; };
        std::vector<PairEdge> pedges;
        for (size_t i = 0; i < pm.local_hull_ccw.size(); ++i) {
            Vec2 e = pm.local_hull_ccw[(i + 1) % pm.local_hull_ccw.size()] - pm.local_hull_ccw[i];
            double len = e.norm();
            if (len > 1e-6) pedges.push_back({len, normalize_angle(-std::atan2(e.y, e.x))});
        }
        std::sort(pedges.begin(), pedges.end(),
                  [](const PairEdge& a, const PairEdge& b) { return a.len > b.len; });
        for (size_t i = 0; i < std::min<size_t>(2, pedges.size()); ++i) {
            add_unique_angle(pm.fast_angles, pedges[i].ang, 0.05);
            add_unique_angle(pm.fast_angles, pedges[i].ang + kPi, 0.05);
        }

        pm.medium_angles = pm.fast_angles;
        for (int k = 0; k < 8; ++k) {
            add_unique_angle(pm.medium_angles, pm.obb.angle + k * (kTwoPi / 8.0), 0.08);
        }
        pm.fine_angles = pm.medium_angles;
    }

    mp.pair_piece = std::move(pm);
    mp.beneficial = true;
    return mp;
}

bool piece_fits_in_sheet(const PieceModel& model, double L, double W, double margin, bool ortho90) {
    const double eff_L = L - 2.0 * margin;
    const double eff_W = W - 2.0 * margin;
    if (eff_L <= 0.0 || eff_W <= 0.0) return false;
    if (model.kind == ShapeKind::Circle) {
        return 2.0 * model.radius <= eff_L && 2.0 * model.radius <= eff_W;
    }
    auto check_angle = [&](double ang) {
        AABB b = model.rotated_local_aabb(ang);
        return b.width() <= eff_L && b.height() <= eff_W;
    };
    if (ortho90) {
        const double ortho_angs[4] = {0.0, kPi * 0.5, kPi, kPi * 1.5};
        for (double a : ortho_angs) {
            if (check_angle(a)) return true;
        }
        return false;
    }
    for (double a : model.fine_angles) {
        if (check_angle(a)) return true;
    }
    // Sweep 360 angles (0.5 deg step over [0, pi)) to guarantee no false negative on diagonal fits
    for (int k = 0; k < 360; ++k) {
        if (check_angle(k * (kPi / 360.0))) return true;
    }
    return false;
}

} // namespace nesting
