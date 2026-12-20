#include "strategies/constructive.hpp"
#include "geometry/collision.hpp"
#include "geometry/vec2.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>

namespace nesting::strategies {

namespace {

inline double binary_slide_axis(const NestingSheet& sheet,
                                const PieceModel& model,
                                TransformedPiece& cur,
                                double dir_x, double dir_y,
                                double max_dist,
                                double tol) {
    if (max_dist <= tol) return 0.0;
    // First probe progressive exponential steps to find first blocking distance quickly!
    double step = std::min(max_dist, std::max(0.5, model.bound_radius * 0.25));
    double lo = 0.0;
    double hi = 0.0;
    bool hit = false;

    while (lo < max_dist) {
        double next_d = std::min(max_dist, lo + step);
        TransformedPiece cand = cur;
        cand.translate(dir_x * next_d, dir_y * next_d);
        if (sheet.collides_any_with_model(cand, model)) {
            hi = next_d;
            hit = true;
            break;
        }
        lo = next_d;
        step *= 2.0;
    }

    if (!hit) {
        cur.translate(dir_x * lo, dir_y * lo);
        return lo;
    }

    // Refine between feasible lo and infeasible hi
    while (hi - lo > tol) {
        double mid = 0.5 * (lo + hi);
        TransformedPiece cand = cur;
        cand.translate(dir_x * mid, dir_y * mid);
        if (sheet.collides_any_with_model(cand, model)) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    if (lo > 0.0) {
        cur.translate(dir_x * lo, dir_y * lo);
    }
    return lo;
}

} // namespace

NestingSheet::NestingSheet(const std::vector<PieceModel>& models,
                           const ConstraintContext& ctx,
                           double custom_L_limit)
    : models_(&models),
      ctx_(&ctx),
      W_(ctx.sheet.width()),
      L_limit_(custom_L_limit),
      g_safe_(ctx.clearance.safe_clearance()),
      margin_(ctx.sheet.margin()) {
    double grid_L = (L_limit_ > 0.0) ? (L_limit_ + 50.0) : std::max(ctx.sheet.length() * 3.0, 18000.0);
    double cell_sz = std::clamp(W_ / 18.0, 35.0, 150.0);
    grid_.init(grid_L, W_ + 20.0, cell_sz, 2048);
    row_horizon_.assign(64, margin_);
    type_min_x_.assign(models.size() * 2, margin_);
}

void NestingSheet::clear() {
    grid_.clear();
    placed_.clear();
    pockets_.clear();
    std::fill(row_horizon_.begin(), row_horizon_.end(), margin_);
    std::fill(type_min_x_.begin(), type_min_x_.end(), margin_);
    max_used_x_ = 0.0;
}

void NestingSheet::rollback_to(size_t saved_placed_count, size_t saved_pockets_count) {
    while (placed_.size() > saved_placed_count) {
        int id = static_cast<int>(placed_.size()) - 1;
        grid_.remove(id);
        placed_.pop_back();
    }
    if (pockets_.size() > saved_pockets_count) {
        pockets_.resize(saved_pockets_count);
    }
    std::fill(row_horizon_.begin(), row_horizon_.end(), margin_);
    std::fill(type_min_x_.begin(), type_min_x_.end(), margin_);
    max_used_x_ = 0.0;
    const int n_rows = static_cast<int>(row_horizon_.size());
    for (const auto& ref : placed_) {
        if (ref.aabb.max_x > max_used_x_) max_used_x_ = ref.aabb.max_x;
        int r0 = std::clamp(static_cast<int>(std::floor((ref.aabb.min_y / W_) * n_rows)), 0, n_rows - 1);
        int r1 = std::clamp(static_cast<int>(std::floor((ref.aabb.max_y / W_) * n_rows)), 0, n_rows - 1);
        for (int r = r0; r <= r1; ++r) {
            if (ref.aabb.max_x > row_horizon_[r]) row_horizon_[r] = ref.aabb.max_x;
        }
    }
}

void NestingSheet::add_placed_unchecked(int piece_type, int set_id, const Pose& pose) {
    TransformedPiece tp;
    tp.set_id = set_id;
    tp.update((*models_)[piece_type], pose);
    int idx = static_cast<int>(placed_.size());
    placed_.push_back(std::move(tp));
    const auto& ref = placed_.back();
    grid_.insert(idx, ref.aabb);
    if (ref.aabb.max_x > max_used_x_) max_used_x_ = ref.aabb.max_x;

    // Update coarse y-skyline
    const int n_rows = static_cast<int>(row_horizon_.size());
    int r0 = std::clamp(static_cast<int>(std::floor((ref.aabb.min_y / W_) * n_rows)), 0, n_rows - 1);
    int r1 = std::clamp(static_cast<int>(std::floor((ref.aabb.max_y / W_) * n_rows)), 0, n_rows - 1);
    for (int r = r0; r <= r1; ++r) {
        if (ref.aabb.max_x > row_horizon_[r]) {
            row_horizon_[r] = ref.aabb.max_x;
        }
    }

    // Record transformed concave pockets for subsequent small piece nesting
    const auto& m = (*models_)[piece_type];
    if (!m.pockets.empty() && pockets_.size() < 400) {
        for (const auto& pk : m.pockets) {
            Vec2 wp{
                ref.pose.x + pk.centroid.x * ref.cos_t - pk.centroid.y * ref.sin_t,
                ref.pose.y + pk.centroid.x * ref.sin_t + pk.centroid.y * ref.cos_t
            };
            if (wp.x > margin_ && wp.y > margin_ && wp.y < W_ - margin_ &&
                (L_limit_ <= 0.0 || wp.x < L_limit_ - margin_)) {
                pockets_.push_back({wp, pk.max_radius});
            }
        }
    }
}

bool NestingSheet::add_placed_checked(int piece_type, int set_id, const Pose& pose) {
    TransformedPiece tp;
    tp.set_id = set_id;
    tp.update((*models_)[piece_type], pose);
    if (tp.aabb.min_x < margin_ - 1e-9 || tp.aabb.min_y < margin_ - 1e-9 ||
        tp.aabb.max_y > W_ - margin_ + 1e-9) {
        return false;
    }
    if (L_limit_ > 0.0 && tp.aabb.max_x > L_limit_ - margin_ + 1e-9) {
        return false;
    }
    if (collides_any(tp)) return false;
    add_placed_unchecked(piece_type, set_id, pose);
    return true;
}

bool NestingSheet::collides_any_with_model(const TransformedPiece& cand,
                                           const PieceModel& ma,
                                           int* out_hit,
                                           int* out_pa,
                                           int* out_pb) const {
    thread_local std::vector<int> neighbors;
    grid_.query(cand.aabb, g_safe_, neighbors);
    for (int j : neighbors) {
        const auto& other = placed_[j];
        int pa = -1, pb = -1;
        if (geom::pieces_collide_fast(cand, ma, other, (*models_)[other.piece_type], g_safe_, &pa, &pb)) {
            if (out_hit) *out_hit = j;
            if (out_pa) *out_pa = pa;
            if (out_pb) *out_pb = pb;
            return true;
        }
    }
    return false;
}

bool NestingSheet::collides_any(const TransformedPiece& cand,
                                int* out_hit,
                                int* out_pa,
                                int* out_pb) const {
    return collides_any_with_model(cand, (*models_)[cand.piece_type], out_hit, out_pa, out_pb);
}

double NestingSheet::find_min_x_on_track(const PieceModel& model,
                                         const TransformedPiece& base_rot,
                                         TransformedPiece& cand,
                                         double y,
                                         double x_lo,
                                         double x_hi,
                                         double slide_tol) const {
    if (x_lo > x_hi) return std::numeric_limits<double>::infinity();

    cand.copy_and_translate_from(base_rot, x_lo, y);

    thread_local std::vector<int> neighbors;
    for (int step = 0; step < 4000; ++step) {
        if (cand.pose.x > x_hi) {
            return std::numeric_limits<double>::infinity();
        }
        grid_.query(cand.aabb, g_safe_, neighbors);
        double max_dx = 0.0;
        bool hit = false;
        for (int j : neighbors) {
            const auto& other = placed_[j];
            int pa = -1, pb = -1;
            if (geom::pieces_collide_fast(cand, model, other, (*models_)[other.piece_type], g_safe_, &pa, &pb)) {
                hit = true;
                double dx = geom::exact_part_slide_right_dx(
                    cand, model, pa, other, (*models_)[other.piece_type], pb, g_safe_, slide_tol);
                if (dx > max_dx) max_dx = dx;
            }
        }
        if (!hit) {
            return cand.pose.x;
        }
        cand.translate(std::max(max_dx, 2e-3), 0.0);
    }
    return std::numeric_limits<double>::infinity();
}

void NestingSheet::refine_contact_pose(const PieceModel& model, Pose& pose, bool prefer_top, bool angle_nestle) const {
    TransformedPiece cur;
    cur.update(model, pose);
    if (collides_any_with_model(cur, model)) return;

    auto do_gravity = [&](TransformedPiece& tp) {
        // 1. Slide left (-x)
        double left_room = tp.aabb.min_x - margin_;
        binary_slide_axis(*this, model, tp, -1.0, 0.0, left_room, 2e-4);

        // 2. Slide vertically (-y or +y)
        if (!prefer_top) {
            double down_room = tp.aabb.min_y - margin_;
            binary_slide_axis(*this, model, tp, 0.0, -1.0, down_room, 2e-4);
        } else {
            double up_room = (W_ - margin_) - tp.aabb.max_y;
            binary_slide_axis(*this, model, tp, 0.0, +1.0, up_room, 2e-4);
        }

        // 3. Slide left (-x) again after vertical settling
        left_room = tp.aabb.min_x - margin_;
        binary_slide_axis(*this, model, tp, -1.0, 0.0, left_room, 2e-4);
    };

    do_gravity(cur);

    // Optional micro-angle nestle: try tiny continuous angle adjustments to flush-mate slanted edges
    if (angle_nestle && model.kind == ShapeKind::Polygon && ctx_->rotation.is_continuous()) {
        static constexpr double kDeltas[6] = {0.06, -0.06, 0.025, -0.025, 0.01, -0.01};
        double best_max_x = cur.aabb.max_x;
        TransformedPiece best_tp = cur;
        for (double da : kDeltas) {
            Pose p2 = cur.pose;
            p2.theta = normalize_angle(p2.theta + da);
            AABB rbox = model.rotated_local_aabb(p2.theta);
            if (rbox.height() > W_ - 2.0 * margin_) continue;
            if (p2.y + rbox.min_y < margin_) p2.y = margin_ - rbox.min_y;
            if (p2.y + rbox.max_y > W_ - margin_) p2.y = (W_ - margin_) - rbox.max_y;
            if (p2.x + rbox.min_x < margin_) p2.x = margin_ - rbox.min_x;

            TransformedPiece cand;
            cand.update(model, p2);
            if (L_limit_ > 0.0 && cand.aabb.max_x > L_limit_ - margin_) {
                double shift_l = cand.aabb.max_x - (L_limit_ - margin_);
                cand.translate(-shift_l, 0.0);
                if (cand.aabb.min_x < margin_) continue;
            }

            if (collides_any_with_model(cand, model)) {
                bool freed = false;
                for (double nudge : {0.5, 1.5, 3.0}) {
                    TransformedPiece tmp = cand;
                    tmp.translate(nudge, 0.0);
                    if ((L_limit_ <= 0.0 || tmp.aabb.max_x <= L_limit_ - margin_) &&
                        !collides_any_with_model(tmp, model)) {
                        cand = std::move(tmp);
                        freed = true;
                        break;
                    }
                }
                if (!freed) continue;
            }
            do_gravity(cand);
            if ((L_limit_ <= 0.0 || cand.aabb.max_x <= L_limit_ - margin_) &&
                cand.aabb.max_x < best_max_x - 0.05) {
                best_max_x = cand.aabb.max_x;
                best_tp = std::move(cand);
            }
        }
        cur = std::move(best_tp);
    }

    pose = cur.pose;
}

bool NestingSheet::find_best_pose(int piece_type,
                                  int copy_ordinal,
                                  const ConstructiveOptions& opts,
                                  Pose& out_pose,
                                  const SolveTimer* timer) const {
    return find_best_pose_custom((*models_)[piece_type], piece_type, copy_ordinal, opts, out_pose, timer);
}

bool NestingSheet::find_best_pose_custom(const PieceModel& model,
                                         int cache_slot,
                                         int copy_ordinal,
                                         const ConstructiveOptions& opts,
                                         Pose& out_pose,
                                         const SolveTimer* timer) const {
    const auto& base_angles =
        (opts.angle_level <= 0) ? model.fast_angles
                                : ((opts.angle_level == 1) ? model.medium_angles : model.fine_angles);

    std::vector<double> angles;
    angles.reserve(base_angles.size());
    if (opts.prefer_horizontal && model.kind == ShapeKind::Polygon) {
        if (!ctx_->rotation.is_continuous()) {
            // In discrete mode (e.g. ortho90), order allowed orthogonal angles by smallest height first
            std::vector<std::pair<double, double>> cand;
            cand.reserve(base_angles.size());
            for (double a : base_angles) {
                double a_use = (opts.pair_mate_180 && (copy_ordinal & 1)) ? normalize_angle(a + kPi) : a;
                if (ctx_->rotation.is_allowed(a_use)) {
                    AABB b = model.rotated_local_aabb(a_use);
                    cand.push_back({b.height(), a_use});
                }
            }
            std::stable_sort(cand.begin(), cand.end(),
                             [](const auto& x, const auto& y) { return x.first < y.first; });
            for (const auto& kv : cand) angles.push_back(kv.second);
        } else {
            // Prioritize horizontal OBB orientations first (great when floor(W / major) wastes height!)
            double h_angs[4] = {model.obb.angle, normalize_angle(model.obb.angle + kPi),
                                normalize_angle(model.obb.angle + kPi * 0.5),
                                normalize_angle(model.obb.angle + kPi * 1.5)};
            for (int k = 0; k < 2; ++k) {
                double a_use = (opts.pair_mate_180 && (copy_ordinal & 1)) ? normalize_angle(h_angs[k] + kPi) : h_angs[k];
                if (ctx_->rotation.is_allowed(a_use)) angles.push_back(a_use);
            }
            // Only add vertical angles as fallback if piece doesn't fit horizontally or small piece
            if (model.area < 0.2 * W_ * W_ * 0.05 || angles.empty()) {
                for (int k = 2; k < 4; ++k) {
                    if (ctx_->rotation.is_allowed(h_angs[k])) angles.push_back(h_angs[k]);
                }
            }
        }
    } else {
        for (double a : base_angles) {
            double a_use = (opts.pair_mate_180 && (copy_ordinal & 1)) ? normalize_angle(a + kPi) : a;
            if (ctx_->rotation.is_allowed(a_use)) {
                angles.push_back(a_use);
            }
        }
    }
    if (angles.empty()) angles.push_back(0.0);

    bool prefer_top = false;
    if (opts.score_mode == PlacementScoreMode::MinMaxXTop) {
        prefer_top = true;
    } else if (opts.score_mode == PlacementScoreMode::MinMaxXAlternating) {
        prefer_top = ((copy_ordinal & 1) != 0);
    }

    const double yw = opts.y_weight;
    auto eval_score = [&](double x_min, double x_max, double y_min, double y_max) -> double {
        double y_pen = 0.0;
        if (opts.score_mode == PlacementScoreMode::WallHugMinMaxX) {
            y_pen = yw * std::min(y_min - margin_, (W_ - margin_) - y_max);
        } else if (prefer_top) {
            y_pen = yw * ((W_ - margin_) - y_max);
        } else {
            y_pen = yw * (y_min - margin_);
        }
        switch (opts.score_mode) {
            case PlacementScoreMode::MinCenterX:
                return 0.5 * (x_min + x_max) + y_pen;
            case PlacementScoreMode::MinMinXBottom:
                return x_min + 0.18 * (x_max - x_min) + y_pen;
            default:
                return x_max + y_pen;
        }
    };

    auto max_x_for_score = [&](double best_sc, double y_min, double y_max, const AABB& rbox) -> double {
        double y_pen = 0.0;
        if (opts.score_mode == PlacementScoreMode::WallHugMinMaxX) {
            y_pen = yw * std::min(y_min - margin_, (W_ - margin_) - y_max);
        } else if (prefer_top) {
            y_pen = yw * ((W_ - margin_) - y_max);
        } else {
            y_pen = yw * (y_min - margin_);
        }
        double rem = best_sc - y_pen;
        switch (opts.score_mode) {
            case PlacementScoreMode::MinCenterX:
                return rem - 0.5 * (rbox.min_x + rbox.max_x);
            case PlacementScoreMode::MinMinXBottom:
                return rem - 0.18 * (rbox.max_x - rbox.min_x) - rbox.min_x;
            default:
                return rem - rbox.max_x;
        }
    };

    double best_score = std::numeric_limits<double>::infinity();
    double best_aabb_max_x = std::numeric_limits<double>::infinity();
    Pose best_pose{};
    bool found = false;

    const double slide_tol = 0.35;
    const double min_x_floor = (cache_slot >= 0 && cache_slot < static_cast<int>(type_min_x_.size()))
                                   ? type_min_x_[cache_slot]
                                   : margin_;

    TransformedPiece base_rot;
    TransformedPiece cand_buf;

    // 1. Direct concave pocket probing for small/medium pieces
    if (opts.enable_pockets && !pockets_.empty()) {
        double min_dim = std::min(model.obb.width, model.obb.height);
        for (const auto& pk : pockets_) {
            if (timer && timer->expired()) return false;
            if (pk.radius * 2.4 < min_dim) continue;
            if (pk.world_pos.x + pk.radius < min_x_floor - model.bound_radius) continue;
            if (found && pk.world_pos.x - model.bound_radius > best_score) continue;
            for (double theta : angles) {
                base_rot.update(model, {0.0, 0.0, theta});
                const AABB& rbox = base_rot.aabb;
                double y = pk.world_pos.y;
                if (y + rbox.min_y < margin_ || y + rbox.max_y > W_ - margin_) continue;
                double x = pk.world_pos.x;
                if (x + rbox.min_x < margin_) x = margin_ - rbox.min_x;
                if (L_limit_ > 0.0 && x + rbox.max_x > L_limit_ - margin_) continue;

                cand_buf.copy_and_translate_from(base_rot, x, y);
                if (!collides_any_with_model(cand_buf, model)) {
                    double left_room = cand_buf.aabb.min_x - margin_;
                    binary_slide_axis(*this, model, cand_buf, -1.0, 0.0, left_room, 0.05);
                    double sc = eval_score(cand_buf.aabb.min_x, cand_buf.aabb.max_x,
                                           cand_buf.aabb.min_y, cand_buf.aabb.max_y);
                    if (sc < best_score) {
                        best_score = sc;
                        best_aabb_max_x = cand_buf.aabb.max_x;
                        best_pose = cand_buf.pose;
                        found = true;
                    }
                }
            }
        }
    }

    // Collect exact critical edge Y coordinates from recent/frontier placed pieces!
    std::vector<double> placed_tops;
    std::vector<double> placed_bots;
    const size_t np_placed = placed_.size();
    const size_t scan_start = (np_placed > 24) ? (np_placed - 24) : 0;
    placed_tops.reserve(np_placed - scan_start);
    placed_bots.reserve(np_placed - scan_start);
    for (size_t i = scan_start; i < np_placed; ++i) {
        if (placed_[i].aabb.max_x >= min_x_floor - 50.0) {
            placed_tops.push_back(placed_[i].aabb.max_y);
            placed_bots.push_back(placed_[i].aabb.min_y);
        }
    }

    const int n_tracks = std::max(8, opts.y_tracks);
    const int n_hrows = static_cast<int>(row_horizon_.size());

    double min_feas_aabb_x = std::numeric_limits<double>::infinity();
    double max_rot_w = 0.0;

    std::vector<double> cand_ys;
    cand_ys.reserve(n_tracks + 56);

    for (double theta : angles) {
        if (timer && timer->expired()) return false;
        base_rot.update(model, {0.0, 0.0, theta});
        const AABB& rbox = base_rot.aabb;
        if (rbox.width() > max_rot_w) max_rot_w = rbox.width();

        double y_lo = margin_ - rbox.min_y;
        double y_hi = (W_ - margin_) - rbox.max_y;
        if (y_lo > y_hi + 1e-9) continue;
        if (y_lo > y_hi) y_lo = y_hi = 0.5 * (y_lo + y_hi);

        double x_lo = std::max(margin_, min_x_floor) - rbox.min_x;
        double x_sheet_hi = (L_limit_ > 0.0) ? ((L_limit_ - margin_) - rbox.max_x)
                                             : std::numeric_limits<double>::infinity();
        if (x_lo > x_sheet_hi + 1e-9) continue;

        // Build candidate Y list: walls + uniform grid + EXACT flush-contact Ys against placed pieces!
        cand_ys.clear();
        cand_ys.push_back(y_lo);
        cand_ys.push_back(y_hi);

        double y_span = y_hi - y_lo;
        for (int t = 1; t < n_tracks; ++t) {
            cand_ys.push_back(y_lo + (static_cast<double>(t) / static_cast<double>(n_tracks)) * y_span);
        }
        for (double top_y : placed_tops) {
            double y_flush = top_y + g_safe_ - rbox.min_y + 0.05;
            if (y_flush >= y_lo && y_flush <= y_hi) cand_ys.push_back(y_flush);
        }
        for (double bot_y : placed_bots) {
            double y_flush = bot_y - g_safe_ - rbox.max_y - 0.05;
            if (y_flush >= y_lo && y_flush <= y_hi) cand_ys.push_back(y_flush);
        }

        // Deduplicate Ys within 3.0 mm while keeping exact walls intact
        std::sort(cand_ys.begin(), cand_ys.end());
        std::vector<double> uniq_ys;
        uniq_ys.reserve(cand_ys.size());
        for (double yv : cand_ys) {
            if (uniq_ys.empty() || yv - uniq_ys.back() >= 3.0 ||
                std::abs(yv - y_lo) < 1e-6 || std::abs(yv - y_hi) < 1e-6) {
                uniq_ys.push_back(yv);
            }
        }

        // Order candidate Ys by lowest estimated score (horizon + gravity bias) for instant branch-and-bound!
        struct YOrder { double y; double prio; };
        std::vector<YOrder> y_order;
        y_order.reserve(uniq_ys.size());
        for (double yv : uniq_ys) {
            double ym = yv + 0.5 * (rbox.min_y + rbox.max_y);
            int hr = std::clamp(static_cast<int>((ym / W_) * n_hrows), 0, n_hrows - 1);
            double yp = (opts.score_mode == PlacementScoreMode::WallHugMinMaxX)
                            ? (yw * std::min(yv + rbox.min_y - margin_, (W_ - margin_) - (yv + rbox.max_y)))
                            : (yw * (prefer_top ? ((W_ - margin_) - (yv + rbox.max_y)) : (yv + rbox.min_y - margin_)));
            y_order.push_back({yv, row_horizon_[hr] + yp});
        }
        std::sort(y_order.begin(), y_order.end(),
                  [](const YOrder& a, const YOrder& b) { return a.prio < b.prio; });

        for (const auto& yo : y_order) {
            double y = yo.y;
            double y_min = y + rbox.min_y;
            double y_max = y + rbox.max_y;

            double x_hi = x_sheet_hi;
            if (found) {
                double x_bound = max_x_for_score(best_score, y_min, y_max, rbox);
                if (x_bound < x_hi) x_hi = x_bound;
            }
            if (x_lo > x_hi) continue;

            double x = find_min_x_on_track(model, base_rot, cand_buf, y, x_lo, x_hi, slide_tol);
            if (!std::isfinite(x)) continue;

            double aabb_min_x = x + rbox.min_x;
            double max_x = x + rbox.max_x;
            if (L_limit_ > 0.0 && max_x > L_limit_ - margin_ + 1e-7) continue;

            if (aabb_min_x < min_feas_aabb_x) min_feas_aabb_x = aabb_min_x;

            double sc = eval_score(aabb_min_x, max_x, y_min, y_max);
            if (sc < best_score) {
                best_score = sc;
                best_aabb_max_x = max_x;
                best_pose = {x, y, theta};
                found = true;
            }
        }
    }

    if (!found) return false;

    // Update exact monotonic lower bound for subsequent copies of the same piece type!
    if (cache_slot >= 0 && cache_slot < static_cast<int>(type_min_x_.size()) && std::isfinite(min_feas_aabb_x)) {
        double max_y_pen = yw * W_;
        double bb_safe_floor = best_aabb_max_x - max_rot_w - max_y_pen;
        double safe_floor = std::min(min_feas_aabb_x, bb_safe_floor) - 10.0;
        if (safe_floor > type_min_x_[cache_slot]) {
            type_min_x_[cache_slot] = safe_floor;
        }
    }

    // 3. Exact gravity slide + micro-angle nestle to < 2e-4 mm contact!
    bool final_prefer_top = prefer_top;
    if (opts.score_mode == PlacementScoreMode::WallHugMinMaxX) {
        AABB rb = model.world_aabb(best_pose);
        final_prefer_top = ((W_ - margin_) - rb.max_y) < (rb.min_y - margin_);
    }
    refine_contact_pose(model, best_pose, final_prefer_top, opts.enable_angle_nestle);
    out_pose = best_pose;
    return true;
}

std::vector<PlacedItem> NestingSheet::to_placed_items() const {
    std::vector<PlacedItem> items;
    items.reserve(placed_.size());
    for (const auto& tp : placed_) {
        items.push_back({tp.piece_type, tp.set_id, tp.pose});
    }
    return items;
}

void assign_valid_set_ids(const ProblemSpec& spec, int n_sets, std::vector<PlacedItem>& items) {
    const int num_types = static_cast<int>(spec.pieces.size());
    std::vector<std::vector<size_t>> by_type(num_types);
    for (size_t i = 0; i < items.size(); ++i) {
        by_type[items[i].piece_type].push_back(i);
    }
    for (int t = 0; t < num_types; ++t) {
        // Sort left-to-right so set_ids progress naturally across the fabric
        std::sort(by_type[t].begin(), by_type[t].end(),
                  [&](size_t a, size_t b) { return items[a].pose.x < items[b].pose.x; });
        int qty = spec.pieces[t].quantity;
        for (size_t k = 0; k < by_type[t].size(); ++k) {
            int sid = static_cast<int>(k / qty) + 1;
            if (sid > n_sets) sid = n_sets;
            items[by_type[t][k]].set_id = sid;
        }
    }
}

namespace {

std::vector<int> build_type_order(const std::vector<PieceModel>& models,
                                  PieceOrderMode mode,
                                  uint64_t seed) {
    std::vector<int> order(models.size());
    std::iota(order.begin(), order.end(), 0);

    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> noise(0.82, 1.18);
    std::vector<double> rand_keys(models.size());
    for (size_t i = 0; i < models.size(); ++i) {
        rand_keys[i] = models[i].area * noise(rng);
    }

    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const auto& ma = models[a];
        const auto& mb = models[b];
        switch (mode) {
            case PieceOrderMode::AreaDesc:
                return ma.area > mb.area;
            case PieceOrderMode::MaxDimDesc:
                return ma.obb.width > mb.obb.width;
            case PieceOrderMode::BBoxAreaDesc:
                return ma.obb.area > mb.obb.area;
            case PieceOrderMode::PerimeterDesc:
                return ma.perimeter > mb.perimeter;
            case PieceOrderMode::ConcaveLargeFirst: {
                double sa = ma.area * (ma.is_concave ? 1.25 : 1.0);
                double sb = mb.area * (mb.is_concave ? 1.25 : 1.0);
                return sa > sb;
            }
            case PieceOrderMode::RandomizedArea:
                return rand_keys[a] > rand_keys[b];
        }
        return ma.area > mb.area;
    });
    return order;
}

} // namespace

Solution run_incremental_constructive(const ProblemSpec& spec,
                                      const std::vector<PieceModel>& models,
                                      const ConstraintContext& ctx,
                                      const ConstructiveOptions& opts,
                                      const SolveTimer& timer) {
    NestingSheet sheet(models, ctx, ctx.sheet.length());
    auto type_order = build_type_order(models, opts.order_mode, opts.seed);

    int n_sets = 0;
    std::vector<int> type_copy_count(models.size(), 0);
    std::vector<PlacedItem> committed_items;

    while (!timer.expired()) {
        int next_set = n_sets + 1;
        bool ok = true;

        size_t saved_placed = sheet.placed().size();
        size_t saved_pockets = sheet.pockets().size();
        std::vector<int> backup_counts = type_copy_count;

        for (int t : type_order) {
            int qty = spec.pieces[t].quantity;
            for (int q = 0; q < qty; ++q) {
                if (timer.expired()) {
                    ok = false;
                    break;
                }
                Pose pose;
                if (!sheet.find_best_pose(t, type_copy_count[t], opts, pose, &timer)) {
                    ok = false;
                    break;
                }
                sheet.add_placed_unchecked(t, next_set, pose);
                type_copy_count[t]++;
            }
            if (!ok) break;
        }

        if (ok) {
            n_sets = next_set;
        } else {
            sheet.rollback_to(saved_placed, saved_pockets);
            type_copy_count = std::move(backup_counts);
            break;
        }
    }

    Solution sol;
    sol.n_sets = n_sets;
    if (n_sets > 0) {
        sol.items = sheet.to_placed_items();
    }
    return sol;
}

bool run_global_multiset_constructive(const ProblemSpec& spec,
                                      const std::vector<PieceModel>& models,
                                      const ConstraintContext& ctx,
                                      int n_sets,
                                      double L_limit,
                                      const ConstructiveOptions& opts,
                                      const SolveTimer& timer,
                                      Solution& out_sol,
                                      double& out_used_length,
                                      const std::vector<MatedPairModel>* mated_pairs) {
    out_sol = Solution{};
    out_used_length = 0.0;
    if (n_sets <= 0) return true;

    // Optional transposed horizontal-band packing: pack on [0, W] x [0, L] (filling full L-length rows!),
    // then map back via exact rigid -90 deg rotation (u, v) -> (v, W - u), theta -> theta - pi/2!
    if (opts.transpose_sheet) {
        ConstraintContext tr_ctx(ctx.sheet.width(), ctx.sheet.length(),
                                 ctx.clearance.safe_clearance(), ctx.sheet.margin());
        tr_ctx.rotation = ctx.rotation;
        ConstructiveOptions tr_opts = opts;
        tr_opts.transpose_sheet = false;
        double tr_limit = (L_limit > 0.0) ? ctx.sheet.width() : -1.0;

        Solution tr_sol;
        double tr_used_w = 0.0;
        if (!run_global_multiset_constructive(spec, models, tr_ctx, n_sets, tr_limit,
                                              tr_opts, timer, tr_sol, tr_used_w, mated_pairs)) {
            return false;
        }
        // Check if fits within actual width W
        const double W = ctx.sheet.width();
        const double margin = ctx.sheet.margin();
        if (tr_used_w > W - margin + 1e-9) {
            return false;
        }

        // Exact rigid -90 deg rotation (NO reflection!): (u, v) -> (v, W - u)
        double max_x = 0.0;
        for (auto& it : tr_sol.items) {
            double u = it.pose.x;
            double v = it.pose.y;
            it.pose.x = v;
            it.pose.y = W - u;
            if (models[it.piece_type].kind == ShapeKind::Polygon) {
                it.pose.theta = normalize_angle(it.pose.theta - kPi * 0.5);
            } else {
                it.pose.theta = 0.0;
            }
            AABB b = models[it.piece_type].world_aabb(it.pose);
            if (b.max_x > max_x) max_x = b.max_x;
        }
        out_used_length = max_x;
        out_sol = std::move(tr_sol);
        assign_valid_set_ids(spec, n_sets, out_sol.items);
        return true;
    }

    NestingSheet sheet(models, ctx, L_limit);
    auto type_order = build_type_order(models, opts.order_mode, opts.seed);

    for (int t : type_order) {
        int remaining = n_sets * spec.pieces[t].quantity;
        int placed_ord = 0;

        // Place precomputed tight 2-piece Mated Super-Pairs when beneficial!
        bool try_pairs = opts.use_mated_pairs && mated_pairs &&
                         t < static_cast<int>(mated_pairs->size()) &&
                         (*mated_pairs)[t].beneficial && remaining >= 2;
        if (try_pairs) {
            const auto& mp = (*mated_pairs)[t];
            const int pair_cache_slot = static_cast<int>(models.size()) + t;
            int pair_ord = 0;
            while (remaining >= 2) {
                if (timer.expired()) return false;
                Pose pair_pose;
                if (!sheet.find_best_pose_custom(mp.pair_piece, pair_cache_slot, pair_ord++, opts, pair_pose, &timer)) {
                    break; // Fall back to placing remaining pieces individually
                }
                // Unpack rigid pair pose into 2 exact individual piece poses!
                double c = std::cos(pair_pose.theta);
                double s = std::sin(pair_pose.theta);
                Pose pose_a{
                    pair_pose.x + mp.rel_pose_a.x * c - mp.rel_pose_a.y * s,
                    pair_pose.y + mp.rel_pose_a.x * s + mp.rel_pose_a.y * c,
                    normalize_angle(pair_pose.theta + mp.rel_pose_a.theta)
                };
                Pose pose_b{
                    pair_pose.x + mp.rel_pose_b.x * c - mp.rel_pose_b.y * s,
                    pair_pose.y + mp.rel_pose_b.x * s + mp.rel_pose_b.y * c,
                    normalize_angle(pair_pose.theta + mp.rel_pose_b.theta)
                };

                size_t saved_p = sheet.placed().size();
                size_t saved_pk = sheet.pockets().size();
                if (sheet.add_placed_checked(t, 1, pose_a) && sheet.add_placed_checked(t, 1, pose_b)) {
                    remaining -= 2;
                    placed_ord += 2;
                } else {
                    sheet.rollback_to(saved_p, saved_pk);
                    break; // Fall back to individual placement
                }
            }
        }

        // Place any remaining individual copies of type t
        while (remaining > 0) {
            if (timer.expired()) return false;
            Pose pose;
            if (!sheet.find_best_pose(t, placed_ord++, opts, pose, &timer)) {
                return false;
            }
            sheet.add_placed_unchecked(t, 1, pose);
            --remaining;
        }
    }

    out_used_length = sheet.used_length();
    out_sol.n_sets = n_sets;
    out_sol.items = sheet.to_placed_items();
    assign_valid_set_ids(spec, n_sets, out_sol.items);
    return true;
}

} // namespace nesting::strategies
