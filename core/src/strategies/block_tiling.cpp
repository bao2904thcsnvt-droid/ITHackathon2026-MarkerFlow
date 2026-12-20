#include "strategies/block_tiling.hpp"
#include "geometry/collision.hpp"
#include "geometry/spatial_grid.hpp"
#include "strategies/constructive.hpp"
#include "strategies/gls_optimizer.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace nesting::strategies {

namespace {

struct BlockTemplate {
    int k_sets = 1;
    double span_x = 0.0; // max_x - min_x (normalized so min_x == margin)
    std::vector<PlacedItem> items;
    std::vector<TransformedPiece> tps;
};

BlockTemplate normalize_block(const std::vector<PieceModel>& models,
                              int k_sets,
                              const std::vector<PlacedItem>& raw_items,
                              double margin) {
    BlockTemplate blk;
    blk.k_sets = k_sets;
    blk.items = raw_items;
    if (raw_items.empty()) return blk;

    double min_x = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    for (const auto& it : raw_items) {
        AABB b = models[it.piece_type].world_aabb(it.pose);
        if (b.min_x < min_x) min_x = b.min_x;
        if (b.max_x > max_x) max_x = b.max_x;
    }

    double shift = margin - min_x;
    blk.span_x = max_x - min_x;
    blk.tps.resize(blk.items.size());
    for (size_t i = 0; i < blk.items.size(); ++i) {
        blk.items[i].pose.x += shift;
        blk.tps[i].set_id = blk.items[i].set_id;
        blk.tps[i].update(models[blk.items[i].piece_type], blk.items[i].pose);
    }
    return blk;
}

// Exact 180-degree rigid rotation of the entire block inside [margin, margin + span_x] x [margin, W - margin].
// Zero reflection! Preserves all internal pairwise distances and boundary margins identically.
BlockTemplate rotate_block_180(const std::vector<PieceModel>& models,
                               const BlockTemplate& src,
                               double W,
                               double margin) {
    BlockTemplate rot;
    rot.k_sets = src.k_sets;
    rot.span_x = src.span_x;
    rot.items.resize(src.items.size());
    rot.tps.resize(src.items.size());

    const double sum_x = 2.0 * margin + src.span_x;
    for (size_t i = 0; i < src.items.size(); ++i) {
        rot.items[i] = src.items[i];
        rot.items[i].pose.x = sum_x - src.items[i].pose.x;
        rot.items[i].pose.y = W - src.items[i].pose.y;
        if (models[src.items[i].piece_type].kind == ShapeKind::Polygon) {
            rot.items[i].pose.theta = normalize_angle(src.items[i].pose.theta + kPi);
        } else {
            rot.items[i].pose.theta = 0.0;
        }
        rot.tps[i].set_id = rot.items[i].set_id;
        rot.tps[i].update(models[rot.items[i].piece_type], rot.items[i].pose);
    }
    return rot;
}

// Check if `blk` shifted horizontally by (+dx, 0) collides with any piece already in `sheet`.
bool shifted_block_collides(const BlockTemplate& blk,
                            double dx,
                            const NestingSheet& sheet) {
    for (const auto& tp : blk.tps) {
        TransformedPiece moved = tp;
        moved.translate(dx, 0.0);
        if (sheet.collides_any(moved)) return true;
    }
    return false;
}

// Find exact leftmost collision-free horizontal shift `dx` for `blk` sliding in from the right
// against all previously placed pieces in `sheet` (guaranteed collision-free!).
double find_interlocking_dx(const BlockTemplate& blk,
                            const NestingSheet& sheet,
                            double g_safe,
                            double margin) {
    if (sheet.placed().empty()) return 0.0;

    // Guaranteed clear right-hand start position
    double hi = std::max(0.0, sheet.used_length() - margin + g_safe + 0.5);
    while (shifted_block_collides(blk, hi, sheet)) {
        hi += std::max(5.0, blk.span_x * 0.25);
    }

    // Slide leftward smoothly until first physical contact with any previous block
    double step = std::clamp(blk.span_x * 0.025, 1.5, 40.0);
    double cur = hi;
    double lo = 0.0;
    bool hit = false;

    while (cur > 0.0) {
        double probe = std::max(0.0, cur - step);
        if (shifted_block_collides(blk, probe, sheet)) {
            lo = probe;
            hi = cur;
            hit = true;
            break;
        }
        cur = probe;
        if (cur == 0.0) return 0.0;
    }

    if (!hit) return cur;

    // Binary search exact interlocking contact to < 1e-3 mm
    for (int it = 0; it < 20 && hi - lo > 1e-3; ++it) {
        double mid = 0.5 * (lo + hi);
        if (shifted_block_collides(blk, mid, sheet)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return hi;
}

// Tile block(s) across [0, L] using pattern (0=direct, 1=B/rot180, 2=rot180/B),
// backfill extra complete sets into remaining tail & cavities, and optionally capture overflow seed.
void evaluate_tiling_pattern(const ProblemSpec& spec,
                             const std::vector<PieceModel>& models,
                             const ConstraintContext& ctx,
                             const BlockTemplate& blk_a,
                             const BlockTemplate& blk_b,
                             int pattern,
                             int n_max,
                             uint64_t seed,
                             const SolveTimer& timer,
                             Solution& out_sol,
                             std::vector<OverflowSeed>& out_overflows) {
    out_sol = Solution{};
    const double L = ctx.sheet.length();
    const double g_safe = ctx.clearance.safe_clearance();
    const double margin = ctx.sheet.margin();

    if (blk_a.span_x + 2.0 * margin > L + 1e-9) return;

    NestingSheet sheet(models, ctx, L);
    int n_tiled = 0;
    int block_idx = 0;

    while (!timer.expired() && n_tiled + blk_a.k_sets <= n_max) {
        const BlockTemplate& cur_blk =
            (pattern == 0) ? blk_a : ((pattern == 1) ? ((block_idx & 1) == 0 ? blk_a : blk_b)
                                                     : ((block_idx & 1) == 0 ? blk_b : blk_a));

        double dx = find_interlocking_dx(cur_blk, sheet, g_safe, margin);
        double new_max_x = margin + cur_blk.span_x + dx;

        if (new_max_x <= L - margin + 1e-9) {
            for (const auto& it : cur_blk.items) {
                Pose p = it.pose;
                p.x += dx;
                sheet.add_placed_unchecked(it.piece_type, 1, p);
            }
            n_tiled += cur_blk.k_sets;
            ++block_idx;
        } else {
            // Capture an overflow seed if adding this block (or 1 single set) barely overflows L!
            if (new_max_x <= L * 1.16 && n_tiled + cur_blk.k_sets <= n_max) {
                OverflowSeed ov;
                ov.n_sets = n_tiled + cur_blk.k_sets;
                ov.used_length = new_max_x;
                ov.items = sheet.to_placed_items();
                for (const auto& it : cur_blk.items) {
                    Pose p = it.pose;
                    p.x += dx;
                    ov.items.push_back({it.piece_type, 1, p});
                }
                assign_valid_set_ids(spec, ov.n_sets, ov.items);
                out_overflows.push_back(std::move(ov));
            }
            break;
        }
    }

    if (n_tiled == 0) return;

    // Tail & Cavity Backfill: greedily insert extra complete sets into ALL remaining gaps + right tail!
    ConstructiveOptions tail_opts;
    tail_opts.order_mode = PieceOrderMode::AreaDesc;
    tail_opts.score_mode = PlacementScoreMode::MinCenterX;
    tail_opts.y_weight = 0.08;
    tail_opts.angle_level = 0;
    tail_opts.y_tracks = 24;
    tail_opts.enable_pockets = true;
    tail_opts.enable_angle_nestle = true;
    tail_opts.seed = seed;

    std::vector<int> type_order(models.size());
    for (size_t i = 0; i < models.size(); ++i) type_order[i] = static_cast<int>(i);
    std::sort(type_order.begin(), type_order.end(),
              [&](int a, int b) { return models[a].area > models[b].area; });

    int extra_sets = 0;
    while (!timer.expired() && n_tiled + extra_sets < n_max) {
        size_t saved_placed = sheet.placed().size();
        size_t saved_pockets = sheet.pockets().size();
        bool ok = true;
        int copy_ord = n_tiled + extra_sets;
        for (int t : type_order) {
            for (int q = 0; q < spec.pieces[t].quantity; ++q) {
                if (timer.expired()) { ok = false; break; }
                Pose pose;
                if (!sheet.find_best_pose(t, copy_ord * spec.pieces[t].quantity + q, tail_opts, pose, &timer)) {
                    ok = false;
                    break;
                }
                sheet.add_placed_unchecked(t, 1, pose);
            }
            if (!ok) break;
        }
        if (ok) {
            ++extra_sets;
        } else {
            sheet.rollback_to(saved_placed, saved_pockets);
            break;
        }
    }

    // Also try creating a tight +1 set overflow seed by packing 1 extra set into unbounded strip!
    int total_n = n_tiled + extra_sets;
    if (total_n < n_max && !timer.expired()) {
        NestingSheet ext_sheet(models, ctx, -1.0);
        for (const auto& tp : sheet.placed()) {
            ext_sheet.add_placed_unchecked(tp.piece_type, 1, tp.pose);
        }
        bool ok_ext = true;
        for (int t : type_order) {
            for (int q = 0; q < spec.pieces[t].quantity; ++q) {
                if (timer.expired()) { ok_ext = false; break; }
                Pose pose;
                if (!ext_sheet.find_best_pose(t, total_n * spec.pieces[t].quantity + q, tail_opts, pose, &timer)) {
                    ok_ext = false;
                    break;
                }
                ext_sheet.add_placed_unchecked(t, 1, pose);
            }
            if (!ok_ext) break;
        }
        if (ok_ext && ext_sheet.used_length() <= L * 1.18) {
            OverflowSeed ov;
            ov.n_sets = total_n + 1;
            ov.used_length = ext_sheet.used_length();
            ov.items = ext_sheet.to_placed_items();
            assign_valid_set_ids(spec, ov.n_sets, ov.items);
            out_overflows.push_back(std::move(ov));
        }
    }

    out_sol.n_sets = total_n;
    out_sol.items = sheet.to_placed_items();
    assign_valid_set_ids(spec, total_n, out_sol.items);
}

} // namespace

Solution quick_interlock_tile_block(const ProblemSpec& spec,
                                    const std::vector<PieceModel>& models,
                                    const ConstraintContext& ctx,
                                    int k_sets,
                                    const std::vector<PlacedItem>& block_items,
                                    int n_max,
                                    const SolveTimer& timer) {
    Solution best;
    if (k_sets <= 0 || block_items.empty() || n_max <= 0) return best;

    const double L = ctx.sheet.length();
    const double W = ctx.sheet.width();
    const double g_safe = ctx.clearance.safe_clearance();
    const double margin = ctx.sheet.margin();

    BlockTemplate blk_a = normalize_block(models, k_sets, block_items, margin);
    if (blk_a.span_x + 2.0 * margin > L + 1e-9) return best;
    BlockTemplate blk_b = rotate_block_180(models, blk_a, W, margin);

    // Try direct (pattern 0) and 180-deg alternating (pattern 1) without slow tail search -> < 15 ms!
    for (int pat = 0; pat < 2; ++pat) {
        if (timer.expired()) break;
        NestingSheet sheet(models, ctx, L);
        int n_tiled = 0;
        int bidx = 0;
        while (!timer.expired() && n_tiled + k_sets <= n_max) {
            const BlockTemplate& cur = (pat == 0 || (bidx & 1) == 0) ? blk_a : blk_b;
            double dx = find_interlocking_dx(cur, sheet, g_safe, margin);
            if (margin + cur.span_x + dx <= L - margin + 1e-9) {
                for (const auto& it : cur.items) {
                    Pose p = it.pose;
                    p.x += dx;
                    sheet.add_placed_unchecked(it.piece_type, 1, p);
                }
                n_tiled += k_sets;
                ++bidx;
            } else {
                break;
            }
        }
        if (n_tiled > best.n_sets) {
            best.n_sets = n_tiled;
            best.items = sheet.to_placed_items();
            assign_valid_set_ids(spec, n_tiled, best.items);
        }
    }
    return best;
}

BlockTilingResult run_periodic_block_tiling(const ProblemSpec& spec,
                                            const std::vector<PieceModel>& models,
                                            const ConstraintContext& ctx,
                                            int current_best_n,
                                            int n_max,
                                            uint64_t seed,
                                            int num_threads,
                                            const SolveTimer& timer,
                                            double tier_time_budget_sec,
                                            const SolutionCallback& on_better,
                                            const std::vector<MatedPairModel>* mated_pairs) {
    BlockTilingResult result;
    result.best_solution.n_sets = current_best_n;
    if (n_max <= 0 || timer.expired()) return result;

    const double tier_deadline = std::min(timer.hard_limit_sec(), timer.elapsed_sec() + tier_time_budget_sec);
    const double W = ctx.sheet.width();
    const double margin = ctx.sheet.margin();

    int total_qty = 0;
    for (const auto& p : spec.pieces) total_qty += p.quantity;

    // Build candidate block jobs (k, order_mode, score_mode, angle_level)
    struct BlockJob {
        int k;
        ConstructiveOptions opts;
        bool compress_gls;
    };

    std::vector<int> k_list;
    for (int k : {1, 2, 3, 4}) {
        if (k <= n_max) k_list.push_back(k);
    }
    if (total_qty <= 18 && n_max >= 10) {
        if (5 <= n_max) k_list.push_back(5);
        if (6 <= n_max) k_list.push_back(6);
    }

    std::vector<BlockJob> jobs;
    uint64_t jseed = seed + 3001;
    for (int k : k_list) {
        // 4 diverse Goldilocks recipes per k
        struct BRec { PieceOrderMode ord; PlacementScoreMode sc; double yw; bool horiz; bool pairs; bool gls; };
        const BRec recs[4] = {
            {PieceOrderMode::AreaDesc, PlacementScoreMode::MinMaxXBottom, 0.08, false, true, true},
            {PieceOrderMode::AreaDesc, PlacementScoreMode::WallHugMinMaxX, 0.09, false, true, true},
            {PieceOrderMode::AreaDesc, PlacementScoreMode::MinMinXBottom, 0.12, true, true, false},
            {PieceOrderMode::AreaDesc, PlacementScoreMode::MinMaxXBottom, 0.08, false, false, false}
        };
        for (int r = 0; r < 4; ++r) {
            ConstructiveOptions opt;
            opt.order_mode = recs[r].ord;
            opt.score_mode = recs[r].sc;
            opt.y_weight = recs[r].yw;
            opt.prefer_horizontal = recs[r].horiz;
            opt.use_mated_pairs = recs[r].pairs;
            opt.angle_level = 0;
            opt.y_tracks = (k <= 2) ? 24 : 20;
            opt.enable_pockets = true;
            opt.enable_angle_nestle = true;
            opt.pair_mate_180 = true;
            opt.seed = jseed++;
            jobs.push_back({k, opt, recs[r].gls && (tier_time_budget_sec >= 1.8)});
        }
    }

    std::mutex mu;
    std::atomic<int> shared_best_n{current_best_n};

    int active_threads = std::max(1, num_threads);
#ifdef _OPENMP
    active_threads = std::min(active_threads, static_cast<int>(jobs.size()));
    #pragma omp parallel for schedule(dynamic, 1) num_threads(active_threads)
#endif
    for (int ji = 0; ji < static_cast<int>(jobs.size()); ++ji) {
        if (timer.expired() || timer.elapsed_sec() >= tier_deadline) continue;
        if (shared_best_n.load(std::memory_order_relaxed) >= n_max) continue;

        const auto& job = jobs[ji];
        Solution blk_sol;
        double used_len = 0.0;
        if (!run_global_multiset_constructive(spec, models, ctx, job.k, -1.0,
                                              job.opts, timer, blk_sol, used_len, mated_pairs)) {
            continue;
        }
        if (blk_sol.items.empty()) continue;

        // Compress the small k-set block tightly with fast Shrink-Strip GLS!
        double rem = tier_deadline - timer.elapsed_sec();
        if (job.compress_gls && rem > 0.25 && blk_sol.items.size() <= 160) {
            GlsOptions gopt;
            gopt.max_iters_per_step = (job.k <= 2) ? 2000 : 1400;
            gopt.initial_shrink_frac = 0.025;
            gopt.min_shrink_frac = 0.0025;
            gopt.seed = job.opts.seed + 555;
            double block_budget = std::min(rem * 0.45, (job.k <= 2) ? 1.2 : 1.8);
            run_shrink_strip_gls(spec, models, ctx, job.k, 0.0, gopt, timer, block_budget,
                                 blk_sol.items, used_len, nullptr);
        }

        if (timer.expired()) continue;

        BlockTemplate blk_a = normalize_block(models, job.k, blk_sol.items, margin);
        BlockTemplate blk_b = rotate_block_180(models, blk_a, W, margin);

        // Evaluate all 3 interlocking tiling patterns (direct, B/rot180, rot180/B)
        for (int pat = 0; pat < 3; ++pat) {
            if (timer.expired() || shared_best_n.load(std::memory_order_relaxed) >= n_max) break;
            Solution cand;
            std::vector<OverflowSeed> local_ovs;
            evaluate_tiling_pattern(spec, models, ctx, blk_a, blk_b, pat, n_max,
                                    job.opts.seed + pat * 17, timer, cand, local_ovs);

            std::lock_guard<std::mutex> lk(mu);
            for (auto& ov : local_ovs) {
                result.overflow_seeds.push_back(std::move(ov));
            }
            if (cand.n_sets > result.best_solution.n_sets) {
                result.best_solution = cand;
                shared_best_n.store(cand.n_sets, std::memory_order_relaxed);
                if (on_better) {
                    on_better(cand, "block_tiling");
                }
            }
        }
    }

    // Keep the tightest overflow seeds sorted by (n_sets desc, used_length asc)
    std::sort(result.overflow_seeds.begin(), result.overflow_seeds.end(),
              [](const OverflowSeed& a, const OverflowSeed& b) {
                  if (a.n_sets != b.n_sets) return a.n_sets > b.n_sets;
                  return a.used_length < b.used_length;
              });
    if (result.overflow_seeds.size() > 16) {
        result.overflow_seeds.resize(16);
    }
    return result;
}

} // namespace nesting::strategies
