#pragma once

#include "geometry.hpp"
#include "json_min.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace checker {

struct PieceSpec {
    std::string piece_id;
    int64_t quantity = 0;
    bool is_circle = false;
    double radius = 0.0;
    std::vector<geom::Pt> vertices;
    double mean_x = 0.0;
    double mean_y = 0.0;
    std::vector<geom::Pt> centered;
    double area = 0.0;
    double signed_area = 0.0;
    double rms_radius = 0.0;
};

struct CheckError {
    std::string code;
    std::vector<int64_t> set_ids;
    std::vector<int> piece_indices;
    std::string message;
    std::optional<geom::Pt> location;
};

struct CheckResult {
    bool valid = false;
    int64_t n = 0;
    int64_t raw_set_count = 0;
    std::vector<int64_t> invalid_set_ids;
    double fabric_area = 0.0;
    double set_area = 0.0;
    double waste_area = 0.0;
    double utilization = 0.0;
    std::optional<double> min_clearance_mm;
    double max_rigid_error_mm = 0.0;
    std::vector<CheckError> errors;
};

inline std::string fmt_fixed(double v, int digits) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(digits) << v;
    return oss.str();
}

// rotation_mode: "free" (any angle) or "ortho90" (only 0/90/180/270 deg), same as exact_checker.py
inline CheckResult check_solution(const jmin::Value& input_data, const jmin::Value& output_data,
                                  const std::string& rotation_mode = "free") {
    if (!input_data.is_object()) throw std::runtime_error("Input JSON root must be an object.");
    const auto* L_val = input_data.get("L");
    const auto* W_val = input_data.get("W");
    const auto* pieces_val = input_data.get("pieces");
    if (!L_val || !W_val || !pieces_val || !L_val->is_number() || !W_val->is_number() || !pieces_val->is_array()) {
        throw std::runtime_error("Input JSON must contain numeric 'L', 'W', and array 'pieces'.");
    }
    const double L = L_val->as_double();
    const double W = W_val->as_double();
    if (L <= 0.0 || W <= 0.0) throw std::runtime_error("Input 'L' and 'W' must be positive.");

    std::map<std::string, PieceSpec> specs;
    std::vector<std::string> spec_order;
    double set_area = 0.0;

    for (const auto& item : pieces_val->arr) {
        if (!item.is_object()) throw std::runtime_error("Each piece spec must be an object.");
        const auto* id_v = item.get("id");
        const auto* qty_v = item.get("quantity");
        if (!id_v || !id_v->is_string() || id_v->s.empty()) {
            throw std::runtime_error("Piece 'id' must be a non-empty string.");
        }
        if (specs.count(id_v->s)) throw std::runtime_error("Duplicate piece id: " + id_v->s);
        if (!qty_v || !qty_v->is_int() || qty_v->i < 1) {
            throw std::runtime_error("Piece quantity must be integer >= 1.");
        }
        const auto* verts_v = item.get("vertices");
        const auto* rad_v = item.get("radius");
        bool has_verts = verts_v && !verts_v->is_null();
        bool has_rad = rad_v && !rad_v->is_null();
        if (has_verts == has_rad) {
            throw std::runtime_error("Piece must define exactly one of 'vertices' or 'radius'.");
        }

        PieceSpec sp;
        sp.piece_id = id_v->s;
        sp.quantity = qty_v->i;
        if (has_rad) {
            if (!rad_v->is_number() || rad_v->as_double() <= 0.0) {
                throw std::runtime_error("Circle radius must be positive finite number.");
            }
            sp.is_circle = true;
            sp.radius = rad_v->as_double();
            sp.area = geom::PI * sp.radius * sp.radius;
            sp.signed_area = sp.area;
            sp.rms_radius = sp.radius;
        } else {
            if (!verts_v->is_array() || verts_v->arr.size() < 3) {
                throw std::runtime_error("Polygon piece must have at least 3 vertices.");
            }
            sp.is_circle = false;
            sp.vertices.reserve(verts_v->arr.size());
            double sx = 0.0, sy = 0.0;
            for (const auto& pt : verts_v->arr) {
                if (!pt.is_array() || pt.arr.size() != 2 || !pt.arr[0].is_number() || !pt.arr[1].is_number()) {
                    throw std::runtime_error("Malformed polygon vertex in input.");
                }
                double x = pt.arr[0].as_double();
                double y = pt.arr[1].as_double();
                sp.vertices.push_back({x, y});
                sx += x;
                sy += y;
            }
            double m = static_cast<double>(sp.vertices.size());
            sp.mean_x = sx / m;
            sp.mean_y = sy / m;
            double sum_sq = 0.0;
            sp.centered.reserve(sp.vertices.size());
            for (const auto& p : sp.vertices) {
                double cx = p.x - sp.mean_x;
                double cy = p.y - sp.mean_y;
                sp.centered.push_back({cx, cy});
                sum_sq += cx * cx + cy * cy;
            }
            sp.rms_radius = std::sqrt(sum_sq / m);
            sp.signed_area = geom::signed_area(sp.vertices);
            sp.area = std::abs(sp.signed_area);
        }
        set_area += static_cast<double>(sp.quantity) * sp.area;
        spec_order.push_back(sp.piece_id);
        specs[sp.piece_id] = std::move(sp);
    }

    CheckResult res;
    res.fabric_area = L * W;
    res.set_area = set_area;
    res.waste_area = res.fabric_area;
    res.utilization = 0.0;

    if (!output_data.is_object()) {
        res.errors.push_back({"INVALID_SCHEMA", {}, {}, "Output JSON must be an object containing a 'placements' list.", std::nullopt});
        return res;
    }
    const auto* pl_val = output_data.get("placements");
    if (!pl_val || !pl_val->is_array()) {
        res.errors.push_back({"INVALID_SCHEMA", {}, {}, "Output JSON must be an object containing a 'placements' list.", std::nullopt});
        return res;
    }

    if (pl_val->arr.empty()) {
        res.valid = true;
        res.n = 0;
        res.raw_set_count = 0;
        res.waste_area = res.fabric_area;
        res.utilization = 0.0;
        res.min_clearance_mm = std::nullopt;
        res.max_rigid_error_mm = 0.0;
        return res;
    }

    std::set<int64_t> seen_sets;
    std::set<int64_t> invalid_sets;
    std::map<int64_t, std::map<std::string, int64_t>> counts_by_set;
    std::map<int64_t, std::vector<int>> indices_by_set;
    std::vector<geom::FittedPiece> fitted_pieces;
    fitted_pieces.reserve(pl_val->arr.size());
    double max_rigid_error = 0.0;

    for (int idx = 0; idx < static_cast<int>(pl_val->arr.size()); ++idx) {
        const auto& item = pl_val->arr[idx];
        if (!item.is_object()) {
            res.errors.push_back({"INVALID_SCHEMA", {}, {idx}, "Placement #" + std::to_string(idx) + " must be a JSON object.", std::nullopt});
            continue;
        }
        const auto* sid_v = item.get("set_id");
        if (!sid_v || !sid_v->is_int()) {
            res.errors.push_back({"INVALID_SCHEMA", {}, {idx}, "Placement #" + std::to_string(idx) + " has non-integer set_id.", std::nullopt});
            continue;
        }
        const int64_t sid = sid_v->i;
        seen_sets.insert(sid);
        indices_by_set[sid].push_back(idx);

        const auto* pid_v = item.get("piece_id");
        if (!pid_v || !pid_v->is_string() || !specs.count(pid_v->s)) {
            invalid_sets.insert(sid);
            res.errors.push_back({"UNKNOWN_PIECE_ID", {sid}, {idx}, "Placement #" + std::to_string(idx) + " (set " + std::to_string(sid) + ") references unknown piece_id.", std::nullopt});
            continue;
        }
        const auto& spec = specs.at(pid_v->s);
        counts_by_set[sid][spec.piece_id] += 1;

        if (spec.is_circle) {
            const auto* verts_v = item.get("vertices");
            if (verts_v && !verts_v->is_null()) {
                invalid_sets.insert(sid);
                res.errors.push_back({"GEOMETRY_TYPE_MISMATCH", {sid}, {idx}, "Circle piece '" + spec.piece_id + "' must not include 'vertices'.", std::nullopt});
                continue;
            }
            const auto* center_v = item.get("center");
            if (!center_v || !center_v->is_array() || center_v->arr.size() != 2) {
                invalid_sets.insert(sid);
                res.errors.push_back({"GEOMETRY_TYPE_MISMATCH", {sid}, {idx}, "Circle piece '" + spec.piece_id + "' must provide center [x, y].", std::nullopt});
                continue;
            }
            if (!center_v->arr[0].is_number() || !center_v->arr[1].is_number()) {
                invalid_sets.insert(sid);
                res.errors.push_back({"INVALID_COORDINATES", {sid}, {idx}, "Circle piece '" + spec.piece_id + "' has invalid center coordinates.", std::nullopt});
                continue;
            }
            double cx = center_v->arr[0].as_double();
            double cy = center_v->arr[1].as_double();
            geom::FittedPiece fp;
            fp.placement_idx = idx;
            fp.set_id = sid;
            fp.piece_id = spec.piece_id;
            fp.is_circle = true;
            fp.cx = cx;
            fp.cy = cy;
            fp.radius = spec.radius;
            fp.min_x = cx - spec.radius;
            fp.min_y = cy - spec.radius;
            fp.max_x = cx + spec.radius;
            fp.max_y = cy + spec.radius;
            fitted_pieces.push_back(std::move(fp));
        } else {
            const auto* center_v = item.get("center");
            if (center_v && !center_v->is_null()) {
                invalid_sets.insert(sid);
                res.errors.push_back({"GEOMETRY_TYPE_MISMATCH", {sid}, {idx}, "Polygon piece '" + spec.piece_id + "' must not include 'center'.", std::nullopt});
                continue;
            }
            const auto* verts_v = item.get("vertices");
            if (!verts_v || !verts_v->is_array()) {
                invalid_sets.insert(sid);
                res.errors.push_back({"GEOMETRY_TYPE_MISMATCH", {sid}, {idx}, "Polygon piece '" + spec.piece_id + "' must provide 'vertices' list.", std::nullopt});
                continue;
            }
            if (verts_v->arr.size() != spec.vertices.size()) {
                invalid_sets.insert(sid);
                res.errors.push_back({
                    "VERTEX_COUNT_MISMATCH",
                    {sid},
                    {idx},
                    "Polygon '" + spec.piece_id + "' (set " + std::to_string(sid) + ", idx " + std::to_string(idx) +
                        ") has " + std::to_string(verts_v->arr.size()) + " vertices, expected " + std::to_string(spec.vertices.size()) + ".",
                    std::nullopt
                });
                continue;
            }
            bool coords_ok = true;
            std::vector<geom::Pt> submitted;
            submitted.reserve(spec.vertices.size());
            double qx_sum = 0.0, qy_sum = 0.0;
            for (const auto& pt : verts_v->arr) {
                if (!pt.is_array() || pt.arr.size() != 2 || !pt.arr[0].is_number() || !pt.arr[1].is_number()) {
                    coords_ok = false;
                    break;
                }
                double x = pt.arr[0].as_double();
                double y = pt.arr[1].as_double();
                submitted.push_back({x, y});
                qx_sum += x;
                qy_sum += y;
            }
            if (!coords_ok) {
                invalid_sets.insert(sid);
                res.errors.push_back({"INVALID_COORDINATES", {sid}, {idx}, "Polygon '" + spec.piece_id + "' contains invalid coordinates.", std::nullopt});
                continue;
            }

            const size_t m = submitted.size();
            const double qx_bar = qx_sum / static_cast<double>(m);
            const double qy_bar = qy_sum / static_cast<double>(m);
            double re = 0.0, im = 0.0, q_sum_sq = 0.0;
            for (size_t k = 0; k < m; ++k) {
                double px = spec.centered[k].x;
                double py = spec.centered[k].y;
                double dqx = submitted[k].x - qx_bar;
                double dqy = submitted[k].y - qy_bar;
                re += px * dqx + py * dqy;
                im += px * dqy - py * dqx;
                q_sum_sq += dqx * dqx + dqy * dqy;
            }
            const double theta = std::atan2(im, re);
            const double cos_t = std::cos(theta);
            const double sin_t = std::sin(theta);

            std::vector<geom::Pt> fitted;
            fitted.reserve(m);
            double rigid_err = 0.0;
            geom::Pt worst_pt = submitted[0];
            for (size_t k = 0; k < m; ++k) {
                double fx = qx_bar + cos_t * spec.centered[k].x - sin_t * spec.centered[k].y;
                double fy = qy_bar + sin_t * spec.centered[k].x + cos_t * spec.centered[k].y;
                fitted.push_back({fx, fy});
                double err = std::hypot(submitted[k].x - fx, submitted[k].y - fy);
                if (err > rigid_err) {
                    rigid_err = err;
                    worst_pt = submitted[k];
                }
            }
            if (rigid_err > max_rigid_error) max_rigid_error = rigid_err;
            if (rigid_err > geom::EPS) {
                invalid_sets.insert(sid);
                std::string hint;
                double sub_signed = geom::signed_area(submitted);
                if (spec.signed_area * sub_signed < 0.0) {
                    hint = " (possible reflection/mirror or reversed vertex winding)";
                } else if (spec.rms_radius > 0.0) {
                    double sub_rms = std::sqrt(q_sum_sq / static_cast<double>(m));
                    double ratio = sub_rms / spec.rms_radius;
                    if (std::abs(ratio - 1.0) > 1e-6) {
                        hint = " (possible scale mismatch factor=" + fmt_fixed(ratio, 6) + ")";
                    } else {
                        hint = " (vertex order shift or shape distortion)";
                    }
                }
                res.errors.push_back({
                    "RIGID_TRANSFORM_VIOLATION",
                    {sid},
                    {idx},
                    "Polygon '" + spec.piece_id + "' (set " + std::to_string(sid) + ", idx " + std::to_string(idx) +
                        ") max vertex error " + fmt_fixed(rigid_err, 9) + " mm > 1e-6 mm" + hint + ".",
                    worst_pt
                });
            }
            if (rotation_mode == "ortho90") {
                constexpr double kHalfPi = 1.57079632679489661923;
                const double q = theta / kHalfPi;
                if (std::abs(q - std::round(q)) * kHalfPi > 1e-5) {
                    invalid_sets.insert(sid);
                    double deg = std::fmod(theta * 180.0 / 3.14159265358979323846 + 360.0, 360.0);
                    res.errors.push_back({
                        "ROTATION_POLICY_VIOLATION",
                        {sid},
                        {idx},
                        "Polygon '" + spec.piece_id + "' (set " + std::to_string(sid) + ", idx " + std::to_string(idx) +
                            ") angle " + fmt_fixed(deg, 4) + " deg violates ortho90 policy {0,90,180,270}.",
                        fitted.empty() ? submitted[0] : fitted[0]
                    });
                }
            }

            geom::FittedPiece fp;
            fp.placement_idx = idx;
            fp.set_id = sid;
            fp.piece_id = spec.piece_id;
            fp.is_circle = false;
            fp.vertices = std::move(fitted);
            geom::build_edges(fp.vertices, fp.edges, fp.min_x, fp.min_y, fp.max_x, fp.max_y);
            fitted_pieces.push_back(std::move(fp));
        }
    }

    // 2. Complete-set validation per set_id
    for (int64_t sid : seen_sets) {
        std::vector<std::string> mismatches;
        for (const auto& pid : spec_order) {
            const auto& spec = specs.at(pid);
            int64_t got = 0;
            auto it_set = counts_by_set.find(sid);
            if (it_set != counts_by_set.end()) {
                auto it_p = it_set->second.find(pid);
                if (it_p != it_set->second.end()) got = it_p->second;
            }
            if (got != spec.quantity) {
                mismatches.push_back(pid + ": got " + std::to_string(got) + ", expected " + std::to_string(spec.quantity));
            }
        }
        if (!mismatches.empty()) {
            invalid_sets.insert(sid);
            std::string joined;
            for (size_t k = 0; k < mismatches.size(); ++k) {
                if (k > 0) joined += "; ";
                joined += mismatches[k];
            }
            res.errors.push_back({
                "INCOMPLETE_SET",
                {sid},
                indices_by_set[sid],
                "Set " + std::to_string(sid) + " is incomplete (" + joined + ").",
                std::nullopt
            });
        }
    }

    // 3. Fabric bounds validation on exact fitted geometry
    for (const auto& fp : fitted_pieces) {
        if (fp.is_circle) {
            double worst_excess = 0.0;
            std::optional<geom::Pt> worst_loc;
            if (fp.cx - fp.radius < -geom::EPS) {
                double ex = -(fp.cx - fp.radius);
                if (ex > worst_excess) { worst_excess = ex; worst_loc = geom::Pt{fp.cx - fp.radius, fp.cy}; }
            }
            if (fp.cx + fp.radius > L + geom::EPS) {
                double ex = (fp.cx + fp.radius) - L;
                if (ex > worst_excess) { worst_excess = ex; worst_loc = geom::Pt{fp.cx + fp.radius, fp.cy}; }
            }
            if (fp.cy - fp.radius < -geom::EPS) {
                double ex = -(fp.cy - fp.radius);
                if (ex > worst_excess) { worst_excess = ex; worst_loc = geom::Pt{fp.cx, fp.cy - fp.radius}; }
            }
            if (fp.cy + fp.radius > W + geom::EPS) {
                double ex = (fp.cy + fp.radius) - W;
                if (ex > worst_excess) { worst_excess = ex; worst_loc = geom::Pt{fp.cx, fp.cy + fp.radius}; }
            }
            if (worst_loc.has_value()) {
                invalid_sets.insert(fp.set_id);
                res.errors.push_back({
                    "OUT_OF_BOUNDS",
                    {fp.set_id},
                    {fp.placement_idx},
                    "Circle '" + fp.piece_id + "' (set " + std::to_string(fp.set_id) + ", idx " + std::to_string(fp.placement_idx) +
                        ") exceeds fabric bounds by " + fmt_fixed(worst_excess, 6) + " mm.",
                    worst_loc
                });
            }
        } else {
            if (fp.min_x < -geom::EPS || fp.max_x > L + geom::EPS || fp.min_y < -geom::EPS || fp.max_y > W + geom::EPS) {
                double worst_excess = 0.0;
                std::optional<geom::Pt> worst_loc;
                for (const auto& v : fp.vertices) {
                    double ex = std::max({0.0, -v.x, v.x - L, -v.y, v.y - W});
                    if (ex > geom::EPS && ex > worst_excess) {
                        worst_excess = ex;
                        worst_loc = v;
                    }
                }
                if (worst_loc.has_value()) {
                    invalid_sets.insert(fp.set_id);
                    res.errors.push_back({
                        "OUT_OF_BOUNDS",
                        {fp.set_id},
                        {fp.placement_idx},
                        "Polygon '" + fp.piece_id + "' (set " + std::to_string(fp.set_id) + ", idx " + std::to_string(fp.placement_idx) +
                            ") exceeds fabric bounds by " + fmt_fixed(worst_excess, 6) + " mm.",
                        worst_loc
                    });
                }
            }
        }
    }

    // 4. Pairwise exact kerf clearance (X-sorted AABB Sweep-and-Prune)
    if (fitted_pieces.size() >= 2) {
        std::vector<size_t> order(fitted_pieces.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t lhs, size_t rhs) {
            if (fitted_pieces[lhs].min_x != fitted_pieces[rhs].min_x) {
                return fitted_pieces[lhs].min_x < fitted_pieces[rhs].min_x;
            }
            return fitted_pieces[lhs].placement_idx < fitted_pieces[rhs].placement_idx;
        });

        const size_t num = order.size();
        size_t seed_idx = 0;
        double seed_aabb2 = std::numeric_limits<double>::infinity();
        for (size_t k = 0; k + 1 < num; ++k) {
            double d2 = geom::aabb_distance2(fitted_pieces[order[k]], fitted_pieces[order[k + 1]]);
            if (d2 < seed_aabb2) {
                seed_aabb2 = d2;
                seed_idx = k;
                if (d2 == 0.0) break;
            }
        }
        auto [seed_dist, _unused] = geom::exact_pair_distance(fitted_pieces[order[seed_idx]], fitted_pieces[order[seed_idx + 1]]);
        double global_min_dist = seed_dist;
        double limit = (global_min_dist < geom::KERF_GAP) ? geom::KERF_GAP : global_min_dist;

        std::vector<CheckError> clearance_errors;
        for (size_t i = 0; i < num; ++i) {
            const auto& a = fitted_pieces[order[i]];
            for (size_t j = i + 1; j < num; ++j) {
                const auto& b = fitted_pieces[order[j]];
                double dx = b.min_x - a.max_x;
                if (dx > limit + 1e-12) break;
                if (dx < 0.0) dx = 0.0;
                double dy = b.min_y - a.max_y;
                if (dy < 0.0) {
                    dy = a.min_y - b.max_y;
                    if (dy < 0.0) dy = 0.0;
                }
                if (dy > limit + 1e-12) continue;
                double lim_pad = limit + 1e-12;
                if (dx * dx + dy * dy > lim_pad * lim_pad) continue;

                auto [dist, loc] = geom::exact_pair_distance(a, b);
                if (dist < global_min_dist) {
                    global_min_dist = dist;
                    limit = (global_min_dist < geom::KERF_GAP) ? geom::KERF_GAP : global_min_dist;
                }
                if (dist < geom::MIN_CLEARANCE) {
                    int idx0 = std::min(a.placement_idx, b.placement_idx);
                    int idx1 = std::max(a.placement_idx, b.placement_idx);
                    std::vector<int64_t> s_ids;
                    if (a.set_id == b.set_id) {
                        s_ids = {a.set_id};
                    } else {
                        s_ids = {std::min(a.set_id, b.set_id), std::max(a.set_id, b.set_id)};
                    }
                    invalid_sets.insert(a.set_id);
                    invalid_sets.insert(b.set_id);
                    clearance_errors.push_back({
                        "CLEARANCE_VIOLATION",
                        std::move(s_ids),
                        {idx0, idx1},
                        "Distance " + fmt_fixed(dist, 6) + " mm < 1.0 mm",
                        loc
                    });
                }
            }
        }
        std::sort(clearance_errors.begin(), clearance_errors.end(), [](const CheckError& lhs, const CheckError& rhs) {
            if (lhs.piece_indices[0] != rhs.piece_indices[0]) return lhs.piece_indices[0] < rhs.piece_indices[0];
            return lhs.piece_indices[1] < rhs.piece_indices[1];
        });
        for (auto& ce : clearance_errors) res.errors.push_back(std::move(ce));
        res.min_clearance_mm = global_min_dist;
    }

    res.valid = res.errors.empty();
    res.raw_set_count = static_cast<int64_t>(seen_sets.size());
    res.invalid_set_ids.assign(invalid_sets.begin(), invalid_sets.end());
    res.max_rigid_error_mm = max_rigid_error;

    if (res.valid) {
        res.n = res.raw_set_count;
        res.waste_area = res.fabric_area - static_cast<double>(res.n) * res.set_area;
        res.utilization = res.fabric_area > 0.0 ? (static_cast<double>(res.n) * res.set_area) / res.fabric_area : 0.0;
    } else {
        res.n = 0;
        res.waste_area = res.fabric_area;
        res.utilization = 0.0;
    }

    return res;
}

inline std::string to_json(const CheckResult& r) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"valid\": " << (r.valid ? "true" : "false") << ",\n";
    out << "  \"n\": " << r.n << ",\n";
    out << "  \"raw_set_count\": " << r.raw_set_count << ",\n";
    out << "  \"invalid_set_ids\": [";
    for (size_t i = 0; i < r.invalid_set_ids.size(); ++i) {
        if (i > 0) out << ", ";
        out << r.invalid_set_ids[i];
    }
    out << "],\n";
    out << "  \"fabric_area\": " << jmin::format_double(r.fabric_area) << ",\n";
    out << "  \"set_area\": " << jmin::format_double(r.set_area) << ",\n";
    out << "  \"waste_area\": " << jmin::format_double(r.waste_area) << ",\n";
    out << "  \"utilization\": " << jmin::format_double(r.utilization) << ",\n";
    out << "  \"min_clearance_mm\": "
        << (r.min_clearance_mm.has_value() ? jmin::format_double(*r.min_clearance_mm) : "null") << ",\n";
    out << "  \"max_rigid_error_mm\": " << jmin::format_double(r.max_rigid_error_mm) << ",\n";
    out << "  \"errors\": [";
    if (!r.errors.empty()) out << "\n";
    for (size_t i = 0; i < r.errors.size(); ++i) {
        const auto& e = r.errors[i];
        out << "    {\n";
        out << "      \"code\": " << jmin::escape_string(e.code) << ",\n";
        out << "      \"set_ids\": [";
        for (size_t k = 0; k < e.set_ids.size(); ++k) {
            if (k > 0) out << ", ";
            out << e.set_ids[k];
        }
        out << "],\n";
        out << "      \"piece_indices\": [";
        for (size_t k = 0; k < e.piece_indices.size(); ++k) {
            if (k > 0) out << ", ";
            out << e.piece_indices[k];
        }
        out << "],\n";
        out << "      \"message\": " << jmin::escape_string(e.message) << ",\n";
        if (e.location.has_value()) {
            out << "      \"location\": [" << jmin::format_double(e.location->x) << ", "
                << jmin::format_double(e.location->y) << "]\n";
        } else {
            out << "      \"location\": null\n";
        }
        out << "    }" << (i + 1 < r.errors.size() ? "," : "") << "\n";
    }
    out << (r.errors.empty() ? "]" : "  ]") << "\n";
    out << "}";
    return out.str();
}

}  // namespace checker
