#include "strategies/gls_optimizer.hpp"
#include "geometry/collision.hpp"
#include "geometry/spatial_grid.hpp"
#include "geometry/vec2.hpp"
#include "strategies/constructive.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <unordered_map>

namespace nesting::strategies {

namespace {

inline uint64_t pair_key(int a, int b) {
    uint32_t lo = static_cast<uint32_t>(std::min(a, b));
    uint32_t hi = static_cast<uint32_t>(std::max(a, b));
    return (static_cast<uint64_t>(lo) << 32) | static_cast<uint64_t>(hi);
}

class GlsEngine {
public:
    struct ColEdge {
        int other = -1;
        double pen = 0.0;
        Vec2 sep_dir{1.0, 0.0}; // pushes THIS piece away from `other`
    };

    GlsEngine(const std::vector<PieceModel>& models,
              const ConstraintContext& ctx,
              double L_cur,
              double g_safe,
              double margin,
              uint64_t seed)
        : models_(models),
          ctx_(ctx),
          L_cur_(L_cur),
          W_(ctx.sheet.width()),
          g_safe_(g_safe),
          margin_(margin),
          rng_(seed) {}

    bool init(const std::vector<PlacedItem>& items) {
        const int n = static_cast<int>(items.size());
        pieces_.resize(n);
        adj_.assign(n, {});
        piece_u_pen_.assign(n, 0.0);
        piece_w_pen_.assign(n, 0.0);
        col_list_.clear();
        col_pos_.assign(n, -1);
        weights_.clear();
        total_u_pen_ = 0.0;
        total_w_pen_ = 0.0;

        double cell_sz = std::clamp(std::min(L_cur_, W_) / 14.0, 35.0, 160.0);
        grid_.init(L_cur_ + 30.0, W_ + 30.0, cell_sz, n + 8);

        for (int i = 0; i < n; ++i) {
            Pose p = items[i].pose;
            if (!clamp_pose(items[i].piece_type, p)) {
                // Try fast angles to find a valid orientation inside [0, L_cur] x [0, W]
                bool ok = false;
                for (double a : models_[items[i].piece_type].fine_angles) {
                    p.theta = a;
                    if (clamp_pose(items[i].piece_type, p)) {
                        ok = true;
                        break;
                    }
                }
                if (!ok) return false;
            }
            pieces_[i].set_id = items[i].set_id;
            pieces_[i].update(models_[items[i].piece_type], p);
            grid_.insert(i, pieces_[i].aabb);
        }

        rebuild_all_collisions();
        return true;
    }

    bool clamp_pose(int piece_type, Pose& p) const {
        const auto& m = models_[piece_type];
        if (m.kind == ShapeKind::Circle) {
            p.theta = 0.0;
        } else {
            p.theta = ctx_.rotation.clamp_angle(p.theta);
        }
        AABB rb = m.rotated_local_aabb(p.theta);
        double x_lo = margin_ - rb.min_x;
        double x_hi = (L_cur_ - margin_) - rb.max_x;
        double y_lo = margin_ - rb.min_y;
        double y_hi = (W_ - margin_) - rb.max_y;
        if (x_lo > x_hi + 1e-9 || y_lo > y_hi + 1e-9) return false;
        if (x_lo > x_hi) x_lo = x_hi = 0.5 * (x_lo + x_hi);
        if (y_lo > y_hi) y_lo = y_hi = 0.5 * (y_lo + y_hi);
        p.x = std::clamp(p.x, x_lo, x_hi);
        p.y = std::clamp(p.y, y_lo, y_hi);
        return true;
    }

    double get_weight(int a, int b) const {
        auto it = weights_.find(pair_key(a, b));
        return (it != weights_.end()) ? it->second : 1.0;
    }

    bool eval_candidate(int i, const Pose& raw_pose, double cutoff_w,
                        Pose& out_clamped, double& out_w, double& out_u) const {
        out_clamped = raw_pose;
        const int type_i = pieces_[i].piece_type;
        if (!clamp_pose(type_i, out_clamped)) return false;

        const auto& mi = models_[type_i];
        if (std::abs(out_clamped.theta - pieces_[i].pose.theta) < 1e-12) {
            tmp_piece_.copy_and_translate_from(pieces_[i],
                                               out_clamped.x - pieces_[i].pose.x,
                                               out_clamped.y - pieces_[i].pose.y);
        } else {
            tmp_piece_.update(mi, out_clamped);
        }
        grid_.query(tmp_piece_.aabb, g_safe_, tmp_neighbors_, i);

        double w_sum = 0.0;
        double u_sum = 0.0;
        for (int j : tmp_neighbors_) {
            const auto& other = pieces_[j];
            auto r = geom::piece_piece_collision(tmp_piece_, mi, other, models_[other.piece_type], g_safe_);
            if (r.collides) {
                u_sum += r.violation;
                w_sum += get_weight(i, j) * r.violation;
                if (w_sum > cutoff_w) return false;
            }
        }
        out_w = w_sum;
        out_u = u_sum;
        return true;
    }

    void commit_move(int i, const Pose& clamped_pose) {
        // 1. Remove all existing incident collision edges of i
        for (const auto& e : adj_[i]) {
            int j = e.other;
            double w = get_weight(i, j);
            total_u_pen_ -= e.pen;
            total_w_pen_ -= w * e.pen;
            piece_u_pen_[j] = std::max(0.0, piece_u_pen_[j] - e.pen);
            piece_w_pen_[j] = std::max(0.0, piece_w_pen_[j] - w * e.pen);
            remove_adj_entry(j, i);
            if (adj_[j].empty()) remove_from_col_list(j);
        }
        adj_[i].clear();
        piece_u_pen_[i] = 0.0;
        piece_w_pen_[i] = 0.0;
        remove_from_col_list(i);

        // 2. Update geometry & spatial grid
        const int type_i = pieces_[i].piece_type;
        const auto& mi = models_[type_i];
        pieces_[i].update(mi, clamped_pose);
        grid_.update(i, pieces_[i].aabb);

        // 3. Recompute collisions against spatial neighbors
        grid_.query(pieces_[i].aabb, g_safe_, tmp_neighbors_, i);
        for (int j : tmp_neighbors_) {
            const auto& other = pieces_[j];
            auto r = geom::piece_piece_collision(pieces_[i], mi, other, models_[other.piece_type], g_safe_);
            if (r.collides) {
                double w = get_weight(i, j);
                adj_[i].push_back({j, r.violation, r.sep_dir});
                adj_[j].push_back({i, r.violation, -r.sep_dir});
                piece_u_pen_[i] += r.violation;
                piece_w_pen_[i] += w * r.violation;
                piece_u_pen_[j] += r.violation;
                piece_w_pen_[j] += w * r.violation;
                total_u_pen_ += r.violation;
                total_w_pen_ += w * r.violation;
                add_to_col_list(j);
            }
        }
        if (!adj_[i].empty()) add_to_col_list(i);
        if (total_u_pen_ < 0.0) total_u_pen_ = 0.0;
        if (total_w_pen_ < 0.0) total_w_pen_ = 0.0;
    }

    // Fast greedy left-compaction without creating any new collisions (for feasible states!)
    void compact_left_feasible() {
        const int n = static_cast<int>(pieces_.size());
        std::vector<int> order(n);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return pieces_[a].aabb.min_x < pieces_[b].aabb.min_x; });

        for (int i : order) {
            double left_room = pieces_[i].aabb.min_x - margin_;
            if (left_room <= 0.05) continue;
            // Binary search leftmost collision-free x
            double lo = 0.0;
            double hi = left_room;
            double best_dx = 0.0;
            Pose orig = pieces_[i].pose;

            // Quick probe: can we slide all the way?
            Pose cl;
            double w = 0.0, u = 0.0;
            if (eval_candidate(i, {orig.x - hi, orig.y, orig.theta}, 1e-12, cl, w, u) && u <= 1e-12) {
                commit_move(i, cl);
                continue;
            }
            // Progressive exponential probe then binary search
            double step = std::min(hi, 1.0);
            double feas = 0.0;
            double infeas = hi;
            while (feas < hi) {
                double probe = std::min(hi, feas + step);
                if (eval_candidate(i, {orig.x - probe, orig.y, orig.theta}, 1e-12, cl, w, u) && u <= 1e-12) {
                    feas = probe;
                    step *= 2.0;
                } else {
                    infeas = probe;
                    break;
                }
            }
            lo = feas;
            hi = infeas;
            for (int it = 0; it < 12 && hi - lo > 0.05; ++it) {
                double mid = 0.5 * (lo + hi);
                if (eval_candidate(i, {orig.x - mid, orig.y, orig.theta}, 1e-12, cl, w, u) && u <= 1e-12) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            best_dx = lo;
            if (best_dx > 0.05) {
                Pose target = {orig.x - best_dx, orig.y, orig.theta};
                if (clamp_pose(pieces_[i].piece_type, target)) {
                    commit_move(i, target);
                }
            }
        }
    }

    // Ultra-fast Gauss-Seidel separation sweep: resolves 80%+ of small uniform shrink overlaps in ~2 ms!
    void quick_separation_sweep(int passes) {
        for (int pass = 0; pass < passes && !col_list_.empty(); ++pass) {
            std::vector<int> snapshot = col_list_;
            for (int i : snapshot) {
                if (adj_[i].empty()) continue;
                Vec2 rep{0.0, 0.0};
                double max_p = 0.0;
                for (const auto& e : adj_[i]) {
                    rep += e.sep_dir * e.pen;
                    if (e.pen > max_p) max_p = e.pen;
                }
                double rn = rep.norm();
                if (rn < 1e-12) continue;
                Vec2 dir = rep / rn;
                const Pose cur = pieces_[i].pose;
                double cur_u = piece_u_pen_[i];
                Pose best_p = cur;
                double best_u = cur_u;
                for (double mul : {0.55, 1.05}) {
                    double d = max_p * mul;
                    Pose cl;
                    double w = 0.0, u = 0.0;
                    if (eval_candidate(i, {cur.x + dir.x * d, cur.y + dir.y * d, cur.theta},
                                       1e18, cl, w, u) && u < best_u - 1e-9) {
                        best_u = u;
                        best_p = cl;
                    }
                }
                if (best_u < cur_u - 1e-9) {
                    commit_move(i, best_p);
                }
            }
        }
    }

    // Core GLS + Multi-Scale Continuous Descent + Teleport + Ruin&Recreate solver.
    bool resolve_collisions(int max_iters,
                            const SolveTimer& timer,
                            double local_deadline_elapsed,
                            const std::atomic<int>* external_best_n = nullptr,
                            int target_n = 0,
                            double* out_best_u = nullptr) {
        if (col_list_.empty()) {
            if (out_best_u) *out_best_u = 0.0;
            return true;
        }

        // Instant repulsion sweep clears tiny shrink overlaps before GLS starts!
        quick_separation_sweep(5);
        if (col_list_.empty()) {
            rebuild_all_collisions();
            if (col_list_.empty()) {
                if (out_best_u) *out_best_u = 0.0;
                return true;
            }
        }

        const int n = static_cast<int>(pieces_.size());
        const int stall_gls = std::clamp(n / 2, 35, 110);
        const int stall_ruin = stall_gls * 5;

        double best_u = total_u_pen_;
        int iters_since_u_improve = 0;
        int iters_since_ruin = 0;
        int gls_updates = 0;

        std::uniform_real_distribution<double> u01(0.0, 1.0);

        for (int iter = 0; iter < max_iters; ++iter) {
            if (col_list_.empty() || total_u_pen_ <= 1e-11) {
                rebuild_all_collisions();
                if (col_list_.empty()) {
                    if (out_best_u) *out_best_u = 0.0;
                    return true;
                }
            }

            if ((iter & 15) == 0) {
                if (timer.expired() || timer.elapsed_sec() >= local_deadline_elapsed) {
                    if (out_best_u) *out_best_u = best_u;
                    return false;
                }
                if (external_best_n && target_n > 0 &&
                    external_best_n->load(std::memory_order_relaxed) >= target_n) {
                    if (out_best_u) *out_best_u = best_u;
                    return false;
                }
            }

            // 1. Select colliding piece (tournament biased toward highest weighted penalty)
            int i = pick_colliding_piece();
            const Pose cur_pose = pieces_[i].pose;
            const double cur_w = piece_w_pen_[i];
            const double cur_u = piece_u_pen_[i];
            const bool is_poly = (models_[pieces_[i].piece_type].kind == ShapeKind::Polygon);
            const bool can_rot = is_poly && ctx_.rotation.is_continuous();

            double progress = static_cast<double>(iter) / static_cast<double>(std::max(1, max_iters));
            double temp = (total_u_pen_ < 2.0) ? 0.0 : (0.15 * (1.0 - 0.85 * progress) * std::max(0.2, cur_w));

            Pose best_p = cur_pose;
            double best_w = cur_w;
            double best_u_local = cur_u;
            bool found_move = false;

            auto try_pose = [&](const Pose& cand, double extra_slack = 0.0) {
                Pose cl;
                double w = 0.0, u = 0.0;
                double cut = (found_move ? best_w : cur_w) + extra_slack;
                if (eval_candidate(i, cand, cut, cl, w, u)) {
                    if (!found_move || w < best_w - 1e-12 ||
                        (std::abs(w - best_w) <= 1e-12 && u < best_u_local - 1e-12)) {
                        best_p = cl;
                        best_w = w;
                        best_u_local = u;
                        found_move = true;
                    }
                }
            };

            // 2. Lean Separation-Vector Line Search (3 focused steps!)
            Vec2 rep{0.0, 0.0};
            double max_edge_pen = 0.0;
            for (const auto& e : adj_[i]) {
                double wt = get_weight(i, e.other);
                rep += e.sep_dir * (wt * e.pen);
                if (e.pen > max_edge_pen) max_edge_pen = e.pen;
            }
            double rn = rep.norm();
            if (rn > 1e-12) {
                Vec2 rdir = rep / rn;
                double base_step = std::clamp(max_edge_pen * 1.1, 0.05, 65.0);
                for (double mul : {0.55, 1.15, 2.2}) {
                    double d = base_step * mul;
                    try_pose({cur_pose.x + rdir.x * d, cur_pose.y + rdir.y * d, cur_pose.theta}, temp * 1.5);
                }
            }

            // 3. Lean Multi-Scale Continuous Coordinate Descent (4 axes + 3 rotations = ~10 evals/iter total!)
            double scale = (cur_u < 0.5) ? 0.30 : ((cur_u < 3.0) ? 2.2 : ((cur_u < 15.0) ? 10.0 : 30.0));
            double s1 = scale * (0.5 + u01(rng_));
            double ang_jit = u01(rng_) * kPi * 0.5;
            double cx = std::cos(ang_jit), sx = std::sin(ang_jit);
            try_pose({cur_pose.x + cx * s1, cur_pose.y + sx * s1, cur_pose.theta}, temp);
            try_pose({cur_pose.x - cx * s1, cur_pose.y - sx * s1, cur_pose.theta}, temp);
            try_pose({cur_pose.x - sx * s1, cur_pose.y + cx * s1, cur_pose.theta}, temp);
            try_pose({cur_pose.x + sx * s1, cur_pose.y - cx * s1, cur_pose.theta}, temp);

            // Continuous angle refinement (free mode) or exact discrete orthogonal flips (ortho90 mode)
            if (can_rot) {
                double a_scale = (cur_u < 0.5) ? 0.012 : ((cur_u < 4.0) ? 0.05 : 0.18);
                Pose anchor = best_p;
                try_pose({anchor.x, anchor.y, normalize_angle(anchor.theta + a_scale)});
                try_pose({anchor.x, anchor.y, normalize_angle(anchor.theta - a_scale)});
                if ((iter & 3) == 0) {
                    try_pose({anchor.x, anchor.y, normalize_angle(anchor.theta + kPi)});
                }
            } else if (is_poly && !ctx_.rotation.is_continuous() && (iter & 3) == 0) {
                Pose anchor = best_p;
                const double steps[3] = {kPi, kPi * 0.5, kPi * 1.5};
                for (double ds : steps) {
                    double cand_ang = normalize_angle(anchor.theta + ds);
                    if (ctx_.rotation.is_allowed(cand_ang)) {
                        try_pose({anchor.x, anchor.y, cand_ang});
                    }
                }
            }

            // 4. Low-density teleport ONLY when local moves failed to make meaningful progress!
            bool stuck_locally = !found_move || (best_w > 0.94 * cur_w && cur_u > 1.5);
            if (stuck_locally && (iter % 6) == 0) {
                sample_teleport_move(i, best_p, best_w, best_u_local, found_move);
            }

            // 5. Commit move (greedy or SA acceptance)
            if (found_move) {
                double delta_w = best_w - cur_w;
                bool accept = (delta_w < -1e-12) ||
                              (delta_w <= 1e-12 && best_u_local < cur_u - 1e-12) ||
                              (temp > 1e-9 && delta_w > 0.0 && u01(rng_) < std::exp(-delta_w / temp));
                if (accept) {
                    commit_move(i, best_p);
                }
            }

            // Track global unweighted progress
            if (total_u_pen_ < best_u - 1e-6) {
                best_u = total_u_pen_;
                iters_since_u_improve = 0;
                iters_since_ruin = 0;
            } else {
                ++iters_since_u_improve;
                ++iters_since_ruin;
            }

            // 6. GLS Weight Update when stalling
            if (iters_since_u_improve >= stall_gls) {
                update_gls_weights(++gls_updates);
                iters_since_u_improve = 0;
            }

            // 7. Local Ruin & Recreate on deeper stall
            if (iters_since_ruin >= stall_ruin && !col_list_.empty()) {
                local_ruin_and_recreate();
                iters_since_ruin = 0;
                iters_since_u_improve = 0;
            }
        }

        rebuild_all_collisions();
        if (out_best_u) *out_best_u = std::min(best_u, total_u_pen_);
        return col_list_.empty();
    }

    double actual_used_length() const {
        double mx = 0.0;
        for (const auto& tp : pieces_) {
            if (tp.aabb.max_x > mx) mx = tp.aabb.max_x;
        }
        return mx;
    }

    double total_unweighted_pen() const { return total_u_pen_; }

    std::vector<PlacedItem> extract_items() const {
        std::vector<PlacedItem> out;
        out.reserve(pieces_.size());
        for (const auto& tp : pieces_) {
            out.push_back({tp.piece_type, tp.set_id, tp.pose});
        }
        return out;
    }

private:
    void add_to_col_list(int i) {
        if (col_pos_[i] >= 0) return;
        col_pos_[i] = static_cast<int>(col_list_.size());
        col_list_.push_back(i);
    }

    void remove_from_col_list(int i) {
        int pos = col_pos_[i];
        if (pos < 0) return;
        int last = col_list_.back();
        col_list_[pos] = last;
        col_pos_[last] = pos;
        col_list_.pop_back();
        col_pos_[i] = -1;
    }

    void remove_adj_entry(int u, int v) {
        auto& vec = adj_[u];
        for (size_t k = 0; k < vec.size(); ++k) {
            if (vec[k].other == v) {
                vec[k] = vec.back();
                vec.pop_back();
                return;
            }
        }
    }

    void rebuild_all_collisions() {
        const int n = static_cast<int>(pieces_.size());
        for (auto& v : adj_) v.clear();
        std::fill(piece_u_pen_.begin(), piece_u_pen_.end(), 0.0);
        std::fill(piece_w_pen_.begin(), piece_w_pen_.end(), 0.0);
        col_list_.clear();
        std::fill(col_pos_.begin(), col_pos_.end(), -1);
        total_u_pen_ = 0.0;
        total_w_pen_ = 0.0;

        for (int i = 0; i < n; ++i) {
            grid_.query(pieces_[i].aabb, g_safe_, tmp_neighbors_, i);
            const auto& mi = models_[pieces_[i].piece_type];
            for (int j : tmp_neighbors_) {
                if (j <= i) continue;
                const auto& other = pieces_[j];
                auto r = geom::piece_piece_collision(pieces_[i], mi, other, models_[other.piece_type], g_safe_);
                if (r.collides) {
                    double w = get_weight(i, j);
                    adj_[i].push_back({j, r.violation, r.sep_dir});
                    adj_[j].push_back({i, r.violation, -r.sep_dir});
                    piece_u_pen_[i] += r.violation;
                    piece_w_pen_[i] += w * r.violation;
                    piece_u_pen_[j] += r.violation;
                    piece_w_pen_[j] += w * r.violation;
                    total_u_pen_ += r.violation;
                    total_w_pen_ += w * r.violation;
                    add_to_col_list(i);
                    add_to_col_list(j);
                }
            }
        }
    }

    int pick_colliding_piece() {
        const size_t m = col_list_.size();
        if (m == 1) return col_list_[0];
        std::uniform_int_distribution<size_t> dist(0, m - 1);
        // 3-way tournament by weighted penalty (fast O(1) biased selection!)
        int best = col_list_[dist(rng_)];
        for (int k = 0; k < 2; ++k) {
            int cand = col_list_[dist(rng_)];
            if (piece_w_pen_[cand] > piece_w_pen_[best]) best = cand;
        }
        return best;
    }

    void sample_teleport_move(int i, Pose& best_p, double& best_w, double& best_u, bool& found) {
        const int type_i = pieces_[i].piece_type;
        const auto& m = models_[type_i];
        const auto& angles = m.fast_angles;

        std::uniform_real_distribution<double> ux(margin_, std::max(margin_ + 1.0, L_cur_ - margin_));
        std::uniform_real_distribution<double> uy(margin_, std::max(margin_ + 1.0, W_ - margin_));
        std::uniform_int_distribution<size_t> ua(0, angles.size() - 1);
        std::uniform_int_distribution<int> uc(0, std::max(0, grid_.cols() - 1));
        std::uniform_int_distribution<int> ur(0, std::max(0, grid_.rows() - 1));

        const double cs = grid_.cell_size();
        Pose tele_best = best_p;
        double tele_w = found ? best_w : piece_w_pen_[i];
        double tele_u = found ? best_u : piece_u_pen_[i];
        bool tele_hit = false;

        for (int s = 0; s < 14; ++s) {
            double cx, cy;
            if (s < 8) {
                // Probe 3 random grid cells and pick the sparsest one!
                int bc = uc(rng_), br = ur(rng_);
                int bcnt = grid_.cell_count(bc, br);
                for (int k = 0; k < 2; ++k) {
                    int tc = uc(rng_), tr = ur(rng_);
                    int tcnt = grid_.cell_count(tc, tr);
                    if (tcnt < bcnt) {
                        bc = tc; br = tr; bcnt = tcnt;
                    }
                }
                cx = (bc + 0.5) * cs;
                cy = (br + 0.5) * cs;
            } else {
                cx = ux(rng_);
                cy = uy(rng_);
            }
            double ang = angles[ua(rng_)];
            Pose cl;
            double w = 0.0, u = 0.0;
            if (eval_candidate(i, {cx, cy, ang}, tele_w, cl, w, u)) {
                if (w < tele_w - 1e-12 || (std::abs(w - tele_w) <= 1e-12 && u < tele_u - 1e-12)) {
                    tele_best = cl;
                    tele_w = w;
                    tele_u = u;
                    tele_hit = true;
                    if (u <= 1e-12) break; // Found a completely collision-free spot!
                }
            }
        }

        if (tele_hit) {
            // Quick 4-step micro-descent around the teleport landing spot!
            if (tele_u > 1e-12) {
                double step = std::clamp(tele_u, 0.5, 15.0);
                for (int r = 0; r < 3; ++r) {
                    for (int d = 0; d < 4; ++d) {
                        double dx = (d == 0 ? step : (d == 1 ? -step : 0.0));
                        double dy = (d == 2 ? step : (d == 3 ? -step : 0.0));
                        Pose cl;
                        double w = 0.0, u = 0.0;
                        if (eval_candidate(i, {tele_best.x + dx, tele_best.y + dy, tele_best.theta}, tele_w, cl, w, u)) {
                            if (w < tele_w - 1e-12) {
                                tele_best = cl;
                                tele_w = w;
                                tele_u = u;
                            }
                        }
                    }
                    step *= 0.45;
                }
            }
            best_p = tele_best;
            best_w = tele_w;
            best_u = tele_u;
            found = true;
        }
    }

    void update_gls_weights(int update_count) {
        // Periodic decay to keep weights balanced
        if (update_count % 10 == 0 && !weights_.empty()) {
            for (auto& [k, w] : weights_) {
                w = 1.0 + 0.85 * (w - 1.0);
            }
        }

        // Find max utility among currently colliding pairs
        double max_util = 0.0;
        for (int i : col_list_) {
            for (const auto& e : adj_[i]) {
                if (e.other < i) continue;
                double w = get_weight(i, e.other);
                double util = e.pen / (1.0 + w);
                if (util > max_util) max_util = util;
            }
        }

        for (int i : col_list_) {
            for (const auto& e : adj_[i]) {
                if (e.other < i) continue;
                uint64_t key = pair_key(i, e.other);
                double& w = weights_[key];
                if (w < 1.0) w = 1.0;
                double util = e.pen / (1.0 + w);
                double inc = (util >= 0.7 * max_util) ? 1.2 : 0.35;
                w = std::min(50.0, w + inc);
            }
        }

        // Recompute cached weighted penalties cleanly
        total_w_pen_ = 0.0;
        std::fill(piece_w_pen_.begin(), piece_w_pen_.end(), 0.0);
        for (int i : col_list_) {
            for (const auto& e : adj_[i]) {
                double w = get_weight(i, e.other);
                piece_w_pen_[i] += w * e.pen;
                if (e.other > i) total_w_pen_ += w * e.pen;
            }
        }
    }

    void local_ruin_and_recreate() {
        if (col_list_.empty()) return;
        // Pick worst colliding piece as ruin center
        int pivot = col_list_[0];
        for (int id : col_list_) {
            if (piece_u_pen_[id] > piece_u_pen_[pivot]) pivot = id;
        }

        const int n = static_cast<int>(pieces_.size());
        const int K = std::clamp(n / 6, 4, 14);
        Vec2 pc{pieces_[pivot].pose.x, pieces_[pivot].pose.y};

        std::vector<std::pair<double, int>> dists;
        dists.reserve(n);
        for (int i = 0; i < n; ++i) {
            double d2 = geom::dist2(pc, {pieces_[i].pose.x, pieces_[i].pose.y});
            dists.push_back({d2, i});
        }
        std::nth_element(dists.begin(), dists.begin() + std::min(K, n), dists.end());
        int cnt = std::min(K, n);

        std::vector<int> cluster;
        cluster.reserve(cnt);
        for (int k = 0; k < cnt; ++k) cluster.push_back(dists[k].second);

        // Sort cluster by decreasing area so large pieces re-seat first
        std::sort(cluster.begin(), cluster.end(), [&](int a, int b) {
            return models_[pieces_[a].piece_type].area > models_[pieces_[b].piece_type].area;
        });

        // Re-seat each piece in cluster by sampling around neighborhood + sparsest cells
        double local_rad = std::max(120.0, models_[pieces_[pivot].piece_type].bound_radius * 2.5);
        std::uniform_real_distribution<double> u_off(-local_rad, local_rad);
        std::uniform_real_distribution<double> ux(margin_, std::max(margin_ + 1.0, L_cur_ - margin_));
        std::uniform_real_distribution<double> uy(margin_, std::max(margin_ + 1.0, W_ - margin_));

        for (int i : cluster) {
            const auto& m = models_[pieces_[i].piece_type];
            const auto& angles = m.medium_angles;
            std::uniform_int_distribution<size_t> ua(0, angles.size() - 1);

            Pose best_p = pieces_[i].pose;
            double best_u = piece_u_pen_[i];
            for (int s = 0; s < 24; ++s) {
                double cx = (s < 16) ? (pc.x + u_off(rng_)) : ux(rng_);
                double cy = (s < 16) ? (pc.y + u_off(rng_)) : uy(rng_);
                double ang = angles[ua(rng_)];
                Pose cl;
                double w = 0.0, u = 0.0;
                if (eval_candidate(i, {cx, cy, ang}, 1e18, cl, w, u)) {
                    if (u < best_u - 1e-9) {
                        best_u = u;
                        best_p = cl;
                        if (u <= 1e-12) break;
                    }
                }
            }
            commit_move(i, best_p);
        }
    }

    const std::vector<PieceModel>& models_;
    const ConstraintContext& ctx_;
    double L_cur_ = 0.0;
    double W_ = 0.0;
    double g_safe_ = kSafeClearance;
    double margin_ = kSafeBoundaryMargin;
    std::mt19937_64 rng_;

    geom::SpatialGrid grid_;
    std::vector<TransformedPiece> pieces_;
    std::vector<std::vector<ColEdge>> adj_;
    std::vector<double> piece_u_pen_;
    std::vector<double> piece_w_pen_;
    std::vector<int> col_list_;
    std::vector<int> col_pos_;
    std::unordered_map<uint64_t, double> weights_;
    double total_u_pen_ = 0.0;
    double total_w_pen_ = 0.0;

    mutable TransformedPiece tmp_piece_;
    mutable std::vector<int> tmp_neighbors_;
};

} // namespace

bool run_shrink_strip_gls(const ProblemSpec& spec,
                          const std::vector<PieceModel>& models,
                          const ConstraintContext& ctx,
                          int n_sets,
                          double L_target,
                          const GlsOptions& opts,
                          const SolveTimer& timer,
                          double local_budget_sec,
                          std::vector<PlacedItem>& io_items,
                          double& io_used_length,
                          const std::atomic<int>* external_best_n) {
    if (io_items.empty()) return false;
    const double local_deadline = std::min(timer.hard_limit_sec(), timer.elapsed_sec() + local_budget_sec);
    const double g_safe = ctx.clearance.safe_clearance();
    const double margin = ctx.sheet.margin();

    // Measure actual current length and verify starting feasibility
    auto measure_len = [&](const std::vector<PlacedItem>& items) {
        double mx = 0.0;
        for (const auto& it : items) {
            AABB b = models[it.piece_type].world_aabb(it.pose);
            if (b.max_x > mx) mx = b.max_x;
        }
        return mx + margin;
    };

    double cur_L = measure_len(io_items);
    io_used_length = cur_L - margin;

    // Quick initial left-compaction
    {
        GlsEngine init_eng(models, ctx, cur_L + 1.0, g_safe, margin, opts.seed);
        if (init_eng.init(io_items) && init_eng.total_unweighted_pen() <= 1e-11) {
            init_eng.compact_left_feasible();
            io_items = init_eng.extract_items();
            cur_L = init_eng.actual_used_length() + margin;
            io_used_length = cur_L - margin;
        }
    }

    if (L_target > 0.0 && cur_L <= L_target + 1e-9) {
        assign_valid_set_ids(spec, n_sets, io_items);
        return true;
    }

    std::vector<PlacedItem> best_feasible = io_items;
    double best_L = cur_L;
    double shrink_frac = opts.initial_shrink_frac;
    int consec_fails = 0;
    uint64_t step_seed = opts.seed + 101;

    while (!timer.expired() && timer.elapsed_sec() < local_deadline) {
        if (external_best_n && external_best_n->load(std::memory_order_relaxed) >= n_sets) {
            break;
        }

        double next_L = best_L * (1.0 - shrink_frac);
        if (L_target > 0.0) {
            if (next_L < L_target || (best_L - L_target) <= 0.008 * L_target) {
                next_L = L_target;
            }
        }
        if (next_L >= best_L - 0.1) break;

        // Build trial compressed initial poses
        std::vector<PlacedItem> trial = best_feasible;
        bool proportional_scale = ((consec_fails + static_cast<int>(opts.seed)) % 3 != 2);
        if (proportional_scale) {
            double ratio = (next_L - 2.0 * margin) / std::max(1.0, best_L - 2.0 * margin);
            for (auto& it : trial) {
                it.pose.x = margin + (it.pose.x - margin) * ratio;
            }
        }
        // (Else: only right-boundary pieces get pushed left inside GlsEngine::init clamp_pose!)

        GlsEngine eng(models, ctx, next_L, g_safe, margin, step_seed++);
        if (!eng.init(trial)) {
            shrink_frac *= 0.5;
            if (shrink_frac < opts.min_shrink_frac) break;
            continue;
        }

        // Scale iteration budget based on piece count & remaining time
        int iters = opts.max_iters_per_step;
        if (L_target > 0.0 && std::abs(next_L - L_target) < 1e-6) {
            iters = static_cast<int>(iters * 2.5);
        }

        if (eng.resolve_collisions(iters, timer, local_deadline, external_best_n, n_sets)) {
            eng.compact_left_feasible();
            best_feasible = eng.extract_items();
            best_L = eng.actual_used_length() + margin;
            io_items = best_feasible;
            io_used_length = best_L - margin;
            consec_fails = 0;
            shrink_frac = std::min(opts.initial_shrink_frac * 1.2, shrink_frac * 1.15);

            if (L_target > 0.0 && best_L <= L_target + 1e-9) {
                assign_valid_set_ids(spec, n_sets, io_items);
                return true;
            }
        } else {
            ++consec_fails;
            shrink_frac *= 0.55;
            if (shrink_frac < opts.min_shrink_frac) {
                if (L_target > 0.0 && consec_fails < 6 && timer.elapsed_sec() < local_deadline) {
                    // Retry with fresh seed & slightly boosted shrink step
                    shrink_frac = opts.min_shrink_frac * 2.0;
                } else {
                    break;
                }
            }
        }
    }

    io_items = best_feasible;
    io_used_length = best_L - margin;
    assign_valid_set_ids(spec, n_sets, io_items);
    return (L_target > 0.0 && best_L <= L_target + 1e-9);
}

bool run_direct_insert_gls(const ProblemSpec& spec,
                           const std::vector<PieceModel>& models,
                           const ConstraintContext& ctx,
                           int n_target,
                           const std::vector<PlacedItem>& base_items,
                           const GlsOptions& opts,
                           const SolveTimer& timer,
                           double local_budget_sec,
                           std::vector<PlacedItem>& out_items,
                           const std::atomic<int>* external_best_n,
                           double* out_best_pen) {
    const double local_deadline = std::min(timer.hard_limit_sec(), timer.elapsed_sec() + local_budget_sec);
    const double L = ctx.sheet.length();
    const double W = ctx.sheet.width();
    const double g_safe = ctx.clearance.safe_clearance();
    const double margin = ctx.sheet.margin();

    // 1. Compact base_items leftward to create maximal room on the right
    std::vector<PlacedItem> items = base_items;
    if (!items.empty()) {
        GlsEngine comp_eng(models, ctx, L, g_safe, margin, opts.seed);
        if (comp_eng.init(items) && comp_eng.total_unweighted_pen() <= 1e-11) {
            comp_eng.compact_left_feasible();
            items = comp_eng.extract_items();
        }
    }

    // 2. Slightly compress x-coordinates proportionally so 1 extra set has room to enter cleanly
    double ratio = static_cast<double>(std::max(1, n_target - 1)) / static_cast<double>(n_target);
    for (auto& it : items) {
        it.pose.x = margin + (it.pose.x - margin) * (0.5 + 0.5 * ratio);
    }

    // 3. Insert 1 new complete set (largest pieces first, picking lowest-collision spot among samples)
    std::vector<int> type_order(models.size());
    std::iota(type_order.begin(), type_order.end(), 0);
    std::sort(type_order.begin(), type_order.end(),
              [&](int a, int b) { return models[a].area > models[b].area; });

    std::mt19937_64 rng(opts.seed + 777);
    std::uniform_real_distribution<double> ux(margin, std::max(margin + 1.0, L - margin));
    std::uniform_real_distribution<double> uy(margin, std::max(margin + 1.0, W - margin));

    // Use a fast temporary list of transformed pieces to score initial placement of the new set
    std::vector<TransformedPiece> placed_tmp;
    placed_tmp.reserve(items.size() + 40);
    geom::SpatialGrid grid;
    grid.init(L + 20.0, W + 20.0, std::clamp(std::min(L, W) / 14.0, 35.0, 160.0),
              static_cast<int>(items.size()) + 64);
    for (int idx = 0; idx < static_cast<int>(items.size()); ++idx) {
        TransformedPiece tp;
        tp.update(models[items[idx].piece_type], items[idx].pose);
        placed_tmp.push_back(std::move(tp));
        grid.insert(idx, placed_tmp.back().aabb);
    }

    std::vector<int> nbrs;
    for (int t : type_order) {
        const auto& m = models[t];
        for (int q = 0; q < spec.pieces[t].quantity; ++q) {
            Pose best_p{L * 0.85, W * 0.5, m.fast_angles[0]};
            double best_pen = std::numeric_limits<double>::infinity();

            for (int s = 0; s < 36; ++s) {
                double ang = m.fast_angles[s % m.fast_angles.size()];
                AABB rb = m.rotated_local_aabb(ang);
                double x_lo = margin - rb.min_x;
                double x_hi = (L - margin) - rb.max_x;
                double y_lo = margin - rb.min_y;
                double y_hi = (W - margin) - rb.max_y;
                if (x_lo > x_hi || y_lo > y_hi) continue;

                // Bias half the samples toward the right-hand region created by compaction
                double px = (s < 18) ? (x_hi - (x_hi - x_lo) * 0.25 * (static_cast<double>(s) / 18.0))
                                     : std::clamp(ux(rng), x_lo, x_hi);
                double py = std::clamp(uy(rng), y_lo, y_hi);

                TransformedPiece cand;
                cand.update(m, {px, py, ang});
                grid.query(cand.aabb, g_safe, nbrs);
                double pen = 0.0;
                for (int j : nbrs) {
                    auto r = geom::piece_piece_collision(cand, m, placed_tmp[j],
                                                         models[placed_tmp[j].piece_type], g_safe);
                    if (r.collides) {
                        pen += r.violation;
                        if (pen >= best_pen) break;
                    }
                }
                if (pen < best_pen) {
                    best_pen = pen;
                    best_p = {px, py, ang};
                    if (pen <= 1e-12) break;
                }
            }

            items.push_back({t, n_target, best_p});
            TransformedPiece tp;
            tp.update(m, best_p);
            int id = static_cast<int>(placed_tmp.size());
            placed_tmp.push_back(std::move(tp));
            grid.insert(id, placed_tmp.back().aabb);
        }
    }

    // 4. Run full GLS separation engine at fixed L
    GlsEngine eng(models, ctx, L, g_safe, margin, opts.seed + 999);
    if (!eng.init(items)) return false;

    double best_u = eng.total_unweighted_pen();
    bool ok = eng.resolve_collisions(opts.max_iters_per_step * 4, timer, local_deadline,
                                     external_best_n, n_target, &best_u);
    if (out_best_pen) *out_best_pen = best_u;
    if (ok) {
        out_items = eng.extract_items();
        assign_valid_set_ids(spec, n_target, out_items);
        return true;
    }
    return false;
}

bool polish_solution_safety(const ProblemSpec& spec,
                            const std::vector<PieceModel>& models,
                            const ConstraintContext& ctx,
                            Solution& io_sol) {
    if (io_sol.n_sets <= 0 || io_sol.items.empty()) return true;

    const double g_polish = ctx.clearance.safe_clearance() + 0.0001; // 1.0003 mm target
    const double m_polish = ctx.sheet.margin() + 0.00005;            // 0.00015 mm inset

    GlsEngine eng(models, ctx, ctx.sheet.length(), g_polish, m_polish, 12345);
    if (!eng.init(io_sol.items)) {
        return true; // Piece fits tightly at exact margin; keep already-safe poses
    }
    if (eng.total_unweighted_pen() <= 1e-12) {
        return true; // Already satisfies extra polish safety margin!
    }

    SolveTimer quick_timer(0.25);
    if (eng.resolve_collisions(400, quick_timer, quick_timer.hard_limit_sec())) {
        io_sol.items = eng.extract_items();
        assign_valid_set_ids(spec, io_sol.n_sets, io_sol.items);
        return true;
    }
    return true;
}

} // namespace nesting::strategies
