#include "strategies/solver_engine.hpp"
#include "constraints/constraints.hpp"
#include "core/json_io.hpp"
#include "core/timer.hpp"
#include "geometry/piece.hpp"
#include "geometry/verifier.hpp"
#include "strategies/block_tiling.hpp"
#include "strategies/constructive.hpp"
#include "strategies/gls_optimizer.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>
#include <thread>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace nesting {

namespace {

int resolve_thread_count(int requested) {
    if (requested > 0) return requested;
#ifdef _OPENMP
    int hw = omp_get_max_threads();
#else
    int hw = static_cast<int>(std::thread::hardware_concurrency());
#endif
    if (hw <= 0) hw = 1;
    // Use up to 16 threads by default for great parallel speedup without excessive overhead
    return std::min(16, hw);
}

struct PhaseOptions {
    int commit_floor = 0;          // an earlier phase already wrote a verified n = floor layout
    bool truncate_progress = true;
    int64_t ts_offset_ms = 0;
};

SolveSummary solve_phase(const ProblemSpec& spec, const SolverConfig& cfg, const PhaseOptions& ph) {
    SolveTimer timer(cfg.time_limit_sec);
    ProgressLogger logger(cfg.progress_jsonl_path, ph.truncate_progress);
    logger.set_ts_offset_ms(ph.ts_offset_ms);

    SolveSummary summary;
    const double sheet_area = spec.L * spec.W;

    // =========================================================================
    // TIER 0: Preprocessing, Geometry Models & Theoretical Upper Bound
    // =========================================================================
    const bool ortho90 = (cfg.rotation_mode == RotationMode::Ortho90);

    std::vector<PieceModel> models;
    models.reserve(spec.pieces.size());
    double set_area = 0.0;
    int total_qty = 0;

    for (int i = 0; i < static_cast<int>(spec.pieces.size()); ++i) {
        models.push_back(build_piece_model(i, spec.pieces[i], ortho90));
        set_area += models.back().area * spec.pieces[i].quantity;
        total_qty += spec.pieces[i].quantity;
    }

    summary.set_area = set_area;

    ConstraintContext ctx(spec.L, spec.W, cfg.clearance_safe, cfg.boundary_margin);
    if (ortho90) {
        ctx.rotation.set_discrete_angles({0.0, kPi * 0.5, kPi, kPi * 1.5});
    }

    bool any_piece_impossible = (spec.pieces.empty() || total_qty <= 0 || set_area <= 1e-12 ||
                                 spec.L <= 0.0 || spec.W <= 0.0);
    if (!any_piece_impossible) {
        for (size_t i = 0; i < models.size(); ++i) {
            if (spec.pieces[i].quantity <= 0) continue;
            if (!piece_fits_in_sheet(models[i], spec.L, spec.W, cfg.boundary_margin, ortho90)) {
                any_piece_impossible = true;
                break;
            }
        }
    }

    int n_max = 0;
    if (!any_piece_impossible) {
        n_max = static_cast<int>(std::floor((sheet_area + 1e-9) / set_area));
    }
    summary.n_max = n_max;

    // Empty / infeasible problem -> return n = 0 immediately!
    if (n_max <= 0) {
        Solution empty_sol;
        empty_sol.n_sets = 0;
        empty_sol.waste_area = sheet_area;
        empty_sol.utilization = 0.0;
        empty_sol.stage = "preprocess";

        if (ph.commit_floor == 0) {
            std::string err;
            write_solution_json_atomic(cfg.output_path, spec, models, empty_sol, &err);
        }
        logger.log(timer.elapsed_ms(), "preprocess", 0, sheet_area, 0.0, false);

        summary.best_solution = empty_sol;
        summary.elapsed_sec = timer.elapsed_sec();
        summary.verified = true;
        summary.min_pair_distance = 1e9;
        return summary;
    }

    const int num_threads = resolve_thread_count(cfg.threads);

    // Precompute tight 2-piece Mated Super-Pairs in parallel (takes < 15 ms total!)
    std::vector<MatedPairModel> mated_pairs(models.size());
#ifdef _OPENMP
    #pragma omp parallel for schedule(dynamic, 1) num_threads(std::min(num_threads, std::max(1, static_cast<int>(models.size()))))
#endif
    for (int i = 0; i < static_cast<int>(models.size()); ++i) {
        if (!timer.expired()) {
            mated_pairs[i] = build_mated_pair_model(models[i], cfg.clearance_safe, ortho90);
        }
    }

    // Thread-safe best solution coordinator + atomic disk writer + verifier gate
    std::mutex best_mu;
    Solution best_sol;
    best_sol.n_sets = 0;
    best_sol.waste_area = sheet_area;
    best_sol.utilization = 0.0;
    best_sol.stage = "preprocess";

    VerificationReport best_verif;
    best_verif.valid = true;
    best_verif.min_pair_distance = 1e9;

    std::atomic<int> atomic_best_n{ph.commit_floor};
    std::atomic<int64_t> last_log_ms{-1000};
    bool output_written = false;

    auto try_commit = [&](Solution cand, const std::string& stage) -> bool {
        if (cand.n_sets <= atomic_best_n.load(std::memory_order_relaxed)) {
            return false;
        }
        const double commit_t0 = timer.elapsed_sec();
        // Tier 4: Safety polish + independent Internal Exact Verifier (with %.10f rounding!)
        Solution polished = cand;
        // BUG-04: polish costs ~0.1 ms per placed piece (2.9 s on 30k circles) and is only an extra
        // buffer on top of the safe clearance; skip it on huge layouts or when time is short.
        if (polished.items.size() <= 4000 && timer.remaining_sec() > 0.3) {
            strategies::polish_solution_safety(spec, models, ctx, polished);
        }
        auto rep = verify_solution_exact(spec, models, polished, kDefaultClearance, true, &ctx.rotation);
        if (!rep.valid) {
            // Fallback to unpolished candidate if polish failed (defensive)
            rep = verify_solution_exact(spec, models, cand, kDefaultClearance, true, &ctx.rotation);
            if (!rep.valid) {
                return false;
            }
            polished = std::move(cand);
        }

        std::lock_guard<std::mutex> lk(best_mu);
        if (polished.n_sets <= best_sol.n_sets || polished.n_sets <= ph.commit_floor) {
            return false;
        }
        polished.waste_area = std::max(0.0, sheet_area - polished.n_sets * set_area);
        polished.utilization = (sheet_area > 0.0) ? ((polished.n_sets * set_area) / sheet_area) : 0.0;
        polished.stage = stage;

        best_sol = std::move(polished);
        best_verif = rep;
        atomic_best_n.store(best_sol.n_sets, std::memory_order_relaxed);

        std::string err;
        if (write_solution_json_atomic(cfg.output_path, spec, models, best_sol, &err)) {
            output_written = true;
        }

        int64_t now_ms = timer.elapsed_ms();
        last_log_ms.store(now_ms, std::memory_order_relaxed);
        logger.log(now_ms, stage, best_sol.n_sets, best_sol.waste_area, best_sol.utilization, false);

        // BUG-04: polish + verify + write of a bigger layout costs about as much again; keep that
        // much (x1.5) in reserve so the last commit can never push us past --time-limit.
        timer.reserve_landing(1.5 * (timer.elapsed_sec() - commit_t0));

        if (best_sol.n_sets >= n_max) {
            timer.request_stop(); // Mathematically optimal n == n_max achieved!
        }
        return true;
    };

    // Start lightweight periodic ~0.5s progress heartbeat thread (when --progress-jsonl is set)
    std::atomic<bool> solve_done{false};
    std::string current_stage = "fast_constructive";
    std::thread heartbeat_thread;
    if (logger.enabled()) {
        heartbeat_thread = std::thread([&]() {
            while (!solve_done.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (solve_done.load(std::memory_order_relaxed)) break;
                int64_t now_ms = timer.elapsed_ms();
                int64_t prev = last_log_ms.load(std::memory_order_relaxed);
                if (now_ms - prev >= 500) {
                    std::lock_guard<std::mutex> lk(best_mu);
                    if (now_ms - last_log_ms.load(std::memory_order_relaxed) >= 500) {
                        last_log_ms.store(now_ms, std::memory_order_relaxed);
                        logger.log(now_ms, current_stage, best_sol.n_sets,
                                   best_sol.waste_area, best_sol.utilization, false);
                    }
                }
            }
        });
    }

    // Collect overflow seeds (feasible layouts of n > best_n with used_length slightly > L) for Tier 3!
    std::vector<strategies::OverflowSeed> overflow_seeds;
    std::mutex seed_mu;
    auto add_overflow_seed = [&](int n_sets, double used_len, std::vector<PlacedItem> items) {
        if (used_len > spec.L * 1.22 || items.empty()) return;
        std::lock_guard<std::mutex> lk(seed_mu);
        overflow_seeds.push_back({n_sets, used_len, std::move(items)});
    };

    // =========================================================================
    // TIER 1: Instant Strip-Probe + Parallel Mated/Global/Transposed Constructive
    // =========================================================================
    {
        // Step 1A: Ultra-fast strip-density probe (~50 ms!) to predict reachable n_est immediately!
        int n_est = 1;
        if (n_max <= 3) {
            n_est = n_max;
        } else {
            int k_probe = std::clamp(n_max / 7, 2, 4);
            strategies::ConstructiveOptions popt;
            popt.order_mode = strategies::PieceOrderMode::AreaDesc;
            popt.score_mode = strategies::PlacementScoreMode::MinMaxXBottom;
            popt.y_weight = 0.08;
            popt.use_mated_pairs = true;
            popt.angle_level = 0;
            popt.y_tracks = 20;
            popt.enable_pockets = true;
            popt.enable_angle_nestle = false;
            popt.seed = cfg.seed;

            Solution psol;
            double plen = 0.0;
            if (strategies::run_global_multiset_constructive(
                    spec, models, ctx, k_probe, -1.0, popt, timer, psol, plen, &mated_pairs) &&
                plen > 1e-6) {
                // Instant (<15ms) interlocking tiling of the probe block guarantees an immediate
                // high-density (~75%+) verified anytime solution even on 1-thread / huge-piece tests!
                Solution tiled_probe = strategies::quick_interlock_tile_block(
                    spec, models, ctx, k_probe, psol.items, n_max, timer);
                if (tiled_probe.n_sets > 0) {
                    try_commit(std::move(tiled_probe), "probe_tiling");
                } else if (plen <= spec.L - cfg.boundary_margin + 1e-9) {
                    try_commit(psol, "fast_probe");
                }
                int est = static_cast<int>(std::floor(0.97 * k_probe * (spec.L / plen)));
                n_est = std::clamp(est, std::max(1, atomic_best_n.load(std::memory_order_relaxed)), n_max);
            }
        }

        // Step 1B: Parallel Elite Constructive Portfolio (Mated Pairs + Global + Transposed + Incremental!)
        if (!timer.expired() && atomic_best_n.load(std::memory_order_relaxed) < n_max) {
            struct GlobalRecipe {
                strategies::PieceOrderMode order;
                strategies::PlacementScoreMode score;
                double y_weight;
                bool prefer_horiz;
                bool use_pairs;
                bool transpose;
                bool incremental;
                int angle_level;
                int y_tracks;
                bool ortho = false;  // run with the 0/90/180/270-degree models (see BUG-13 below)
            };
            std::vector<GlobalRecipe> recipes = {
                // Goldilocks Mated Super-Pairs recipes (sweet spot y_weight = 0.05..0.11!)
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMaxXBottom, 0.08, false, true, false, false, 0, 24},
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMaxXBottom, 0.05, false, true, false, false, 0, 24},
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::WallHugMinMaxX, 0.09, false, true, false, false, 0, 24},
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMaxXAlternating, 0.08, false, true, false, false, 0, 24},
                {strategies::PieceOrderMode::MaxDimDesc, strategies::PlacementScoreMode::MinMaxXBottom, 0.08, false, true, false, false, 0, 24},
                // Transposed Horizontal-Band recipe (packs full L-length rows!)
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMaxXBottom, 0.08, false, true, true, false, 0, 22},
                // Single-piece global interlocking & horizontal-grain recipes
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMaxXBottom, 0.08, false, false, false, false, 0, 24},
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMinXBottom, 0.10, true, true, false, false, 0, 22},
                // Fast incremental fallback (guarantees anytime progress on uneven/huge-n sets)
                {strategies::PieceOrderMode::AreaDesc, strategies::PlacementScoreMode::MinMaxXBottom, 0.08, false, false, false, true, 0, 18}
            };

            if (cfg.strategy == StrategyMode::Fast) {
                // BUG-12: "Instant Bottom-Left" = 2 best mated recipes + incremental fallback only
                recipes = {recipes[0], recipes[1], recipes.back()};
            }

            // BUG-13: when small sets repeat many times the free-angle constructive can finish a few
            // sets below the same recipe restricted to 0/90/180/270 deg (syn_16, 1-4 threads: 269 vs
            // 271). An ortho layout is a valid free layout (same local frames, verified with free
            // rules), so run that recipe in the free portfolio too. Only for "many small sets"
            // (n_max >= 2 x pieces per set): on large garment sets (n_max ~16-40, 26-40 pieces) the
            // extra recipe cost 1 set at 2 threads (set_000422) and never helped.
            const bool add_ortho_recipe = !ortho90 &&
                                          static_cast<int64_t>(n_max) * static_cast<int64_t>(total_qty) > 400 &&
                                          n_max >= 2 * total_qty;
            std::vector<PieceModel> ortho_models;
            std::vector<MatedPairModel> ortho_pairs;
            ConstraintContext ortho_ctx(spec.L, spec.W, cfg.clearance_safe, cfg.boundary_margin);
            if (add_ortho_recipe) {
                ortho_ctx.rotation.set_discrete_angles({0.0, kPi * 0.5, kPi, kPi * 1.5});
                ortho_models.reserve(spec.pieces.size());
                for (int i = 0; i < static_cast<int>(spec.pieces.size()); ++i) {
                    ortho_models.push_back(build_piece_model(i, spec.pieces[i], true));
                    ortho_pairs.push_back(build_mated_pair_model(ortho_models.back(), cfg.clearance_safe, true));
                }
                GlobalRecipe r = recipes[0];
                r.ortho = true;
                // index 0 on one thread (recipes then run in order), else start it alongside recipe 0
                recipes.insert(recipes.begin() + (num_threads > 1 ? 1 : 0), r);
            }
            const double tier1_limit = (cfg.strategy == StrategyMode::Fast)
                                           ? std::min(timer.hard_limit_sec(), 1.5)
                                           : std::min(timer.hard_limit_sec() * 0.42, 6.5);

            int g_threads = std::min(num_threads, static_cast<int>(recipes.size()));
#ifdef _OPENMP
            #pragma omp parallel for schedule(dynamic, 1) num_threads(g_threads)
#endif
            for (int ri = 0; ri < static_cast<int>(recipes.size()); ++ri) {
                if (timer.expired() || timer.elapsed_sec() >= tier1_limit) continue;
                if (atomic_best_n.load(std::memory_order_relaxed) >= n_max) continue;
                const bool use_ortho = recipes[ri].ortho;
                const std::vector<PieceModel>& rmodels = use_ortho ? ortho_models : models;
                const ConstraintContext& rctx = use_ortho ? ortho_ctx : ctx;
                const std::vector<MatedPairModel>* rpairs = use_ortho ? &ortho_pairs : &mated_pairs;

                strategies::ConstructiveOptions opt;
                opt.order_mode = recipes[ri].order;
                opt.score_mode = recipes[ri].score;
                opt.y_weight = recipes[ri].y_weight;
                opt.prefer_horizontal = recipes[ri].prefer_horiz;
                opt.use_mated_pairs = recipes[ri].use_pairs;
                opt.transpose_sheet = recipes[ri].transpose;
                opt.angle_level = recipes[ri].angle_level;
                opt.y_tracks = recipes[ri].y_tracks;
                opt.enable_pockets = true;
                opt.enable_angle_nestle = !recipes[ri].incremental;
                opt.pair_mate_180 = true;
                opt.seed = cfg.seed + 100 + ri;

                if (recipes[ri].incremental) {
                    Solution s = strategies::run_incremental_constructive(spec, rmodels, rctx, opt, timer);
                    if (s.n_sets > atomic_best_n.load(std::memory_order_relaxed)) {
                        try_commit(std::move(s), "fast_constructive");
                    }
                    continue;
                }

                int probe_n = std::min(n_max, std::max(n_est, atomic_best_n.load(std::memory_order_relaxed) + 1));
                // Adapt track density cleanly on very large piece counts (> 500 pieces) so recipe finishes fast!
                if (probe_n * total_qty > 500 && opt.y_tracks > 14) {
                    opt.y_tracks = 14;
                    opt.enable_angle_nestle = false;
                }
                Solution sol;
                double used_len = 0.0;
                double strip_limit = opt.transpose_sheet ? spec.L : -1.0;
                if (!strategies::run_global_multiset_constructive(
                        spec, rmodels, rctx, probe_n, strip_limit, opt, timer, sol, used_len, rpairs)) {
                    // If transposed failed at probe_n, try one step lower if better than current best
                    if (opt.transpose_sheet && probe_n - 1 > atomic_best_n.load(std::memory_order_relaxed)) {
                        Solution s_lo;
                        double u_lo = 0.0;
                        if (strategies::run_global_multiset_constructive(
                                spec, rmodels, rctx, probe_n - 1, strip_limit, opt, timer, s_lo, u_lo, rpairs) &&
                            u_lo <= spec.L - cfg.boundary_margin + 1e-9) {
                            try_commit(std::move(s_lo), "transposed_constructive");
                        }
                    }
                    continue;
                }

                const std::string st_name = opt.transpose_sheet
                                                ? "transposed_constructive"
                                                : (opt.use_mated_pairs ? "mated_constructive" : "global_constructive");

                if (used_len <= spec.L - cfg.boundary_margin + 1e-9) {
                    try_commit(sol, st_name);
                    int n_jump = probe_n + 1;
                    if (!opt.transpose_sheet && used_len > 1e-6) {
                        int est = static_cast<int>(std::floor(probe_n * (spec.L / used_len)));
                        n_jump = std::clamp(est, probe_n + 1, n_max);
                    }
                    while (n_jump > atomic_best_n.load(std::memory_order_relaxed) &&
                           !timer.expired() && timer.elapsed_sec() < tier1_limit) {
                        Solution s2;
                        double u2 = 0.0;
                        if (strategies::run_global_multiset_constructive(
                                spec, rmodels, rctx, n_jump, strip_limit, opt, timer, s2, u2, rpairs)) {
                            if (u2 <= spec.L - cfg.boundary_margin + 1e-9) {
                                try_commit(std::move(s2), st_name);
                                if (n_jump >= n_max) break;
                                ++n_jump;
                            } else {
                                if (!opt.transpose_sheet) add_overflow_seed(n_jump, u2, std::move(s2.items));
                                int next_t = atomic_best_n.load(std::memory_order_relaxed) + 1;
                                if (n_jump > next_t) {
                                    n_jump = next_t;
                                } else {
                                    break;
                                }
                            }
                        } else {
                            break;
                        }
                    }
                } else {
                    if (!opt.transpose_sheet) add_overflow_seed(probe_n, used_len, std::move(sol.items));
                    // Estimate exact fitting n_down directly from used_len and commit it!
                    if (!opt.transpose_sheet && used_len > 1e-6 && !timer.expired() &&
                        timer.elapsed_sec() < tier1_limit) {
                        int n_down = static_cast<int>(std::floor(probe_n * (spec.L / used_len)));
                        n_down = std::min(probe_n - 1, std::max(1, n_down));
                        if (n_down > atomic_best_n.load(std::memory_order_relaxed)) {
                            Solution sd;
                            double ud = 0.0;
                            if (strategies::run_global_multiset_constructive(
                                    spec, rmodels, rctx, n_down, -1.0, opt, timer, sd, ud, rpairs)) {
                                if (ud <= spec.L - cfg.boundary_margin + 1e-9) {
                                    try_commit(std::move(sd), st_name);
                                } else {
                                    add_overflow_seed(n_down, ud, std::move(sd.items));
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // TIER 2: Periodic Interlocking Block Nesting (k = 1..4+, 180-deg pairs)
    // =========================================================================
    bool run_tier2 = (cfg.strategy == StrategyMode::Auto || cfg.strategy == StrategyMode::Block);
    if (run_tier2 && !timer.expired() && atomic_best_n.load(std::memory_order_relaxed) < n_max) {
        {
            std::lock_guard<std::mutex> lk(best_mu);
            current_stage = "block_tiling";
        }
        double rem = timer.remaining_sec();
        double tier2_budget = (cfg.strategy == StrategyMode::Block)
                                  ? rem
                                  : std::min(rem * 0.22, std::max(0.8, std::min(10.0, cfg.time_limit_sec * 0.16)));

        auto block_res = strategies::run_periodic_block_tiling(
            spec, models, ctx,
            atomic_best_n.load(std::memory_order_relaxed),
            n_max,
            cfg.seed + 500,
            num_threads,
            timer,
            tier2_budget,
            [&](const Solution& cand, const std::string& st) {
                try_commit(cand, st);
            },
            &mated_pairs);

        for (auto& ov : block_res.overflow_seeds) {
            add_overflow_seed(ov.n_sets, ov.used_length, std::move(ov.items));
        }
    }

    // =========================================================================
    // TIER 3: Collision-Driven Continuous Optimization (Sparrow GLS + SA + R&R)
    //         with Smart Early-Stop for Runtime Tie-Breaker Dominance!
    // =========================================================================
    bool run_tier3 = (cfg.strategy == StrategyMode::Auto || cfg.strategy == StrategyMode::Gls);
    if (run_tier3 && !timer.expired() && atomic_best_n.load(std::memory_order_relaxed) < n_max) {
        {
            std::lock_guard<std::mutex> lk(best_mu);
            current_stage = "gls_continuous";
        }

        int round = 0;
        int tracked_target_n = -1;
        double target_start_sec = timer.elapsed_sec();
        double last_progress_sec = target_start_sec;
        double best_seen_L = std::numeric_limits<double>::infinity();
        double best_direct_pen = std::numeric_limits<double>::infinity();

        while (!timer.expired() && atomic_best_n.load(std::memory_order_relaxed) < n_max) {
            int n_target = atomic_best_n.load(std::memory_order_relaxed) + 1;
            double now_sec = timer.elapsed_sec();
            double rem = timer.remaining_sec();
            if (rem < 0.08) break;

            // Reset Smart Early-Stop trackers whenever we advance to a higher n_target!
            if (n_target != tracked_target_n) {
                tracked_target_n = n_target;
                target_start_sec = now_sec;
                last_progress_sec = now_sec;
                best_seen_L = std::numeric_limits<double>::infinity();
                best_direct_pen = std::numeric_limits<double>::infinity();
                round = 0;
            }

            // Gather current best solution & any overflow seeds matching n_target
            std::vector<PlacedItem> base_items;
            std::vector<strategies::OverflowSeed> target_seeds;
            {
                std::lock_guard<std::mutex> lk(best_mu);
                base_items = best_sol.items;
            }
            {
                std::lock_guard<std::mutex> lk(seed_mu);
                for (const auto& ov : overflow_seeds) {
                    if (ov.n_sets == n_target) {
                        target_seeds.push_back(ov);
                    }
                }
                std::sort(target_seeds.begin(), target_seeds.end(),
                          [](const auto& a, const auto& b) { return a.used_length < b.used_length; });
            }
            if (!target_seeds.empty() && target_seeds[0].used_length < best_seen_L) {
                best_seen_L = target_seeds[0].used_length;
            }

            // Smart Early-Stop check (only after at least 1 full GLS round on current n_target):
            // Exits cleanly instead of burning 110s when n+1 is geometrically unreachable or stalled,
            // winning the competition runtime tie-breaker whenever WA is tied!
            if (round >= 1) {
                double stall_sec = now_sec - last_progress_sec;
                double target_elapsed = now_sec - target_start_sec;
                double excess_ratio = std::isfinite(best_seen_L)
                                          ? ((best_seen_L - spec.L) / std::max(1.0, spec.L))
                                          : 0.20;
                bool hopeless_gap = (excess_ratio > 0.065 && best_direct_pen > 18.0 &&
                                     target_elapsed >= 8.0 && stall_sec >= 8.0);
                bool medium_stall = (excess_ratio > 0.030 && stall_sec >= 14.0);
                bool close_stall = (stall_sec >= 24.0);
                if (hopeless_gap || medium_stall || close_stall) {
                    break;
                }
            }

            // Give each GLS round balanced continuous runway (5..14s) so Shrink-Strip converges
            // AND Smart Early-Stop can check progress periodically without waiting 22s!
            double round_budget = std::min(rem, std::max(5.0, std::min(14.0, rem * 0.70)));
            int w_threads = std::max(1, num_threads);

            double round_min_L = std::numeric_limits<double>::infinity();
            double round_min_pen = std::numeric_limits<double>::infinity();
            std::mutex metric_mu;

#ifdef _OPENMP
            #pragma omp parallel num_threads(w_threads)
#endif
            {
#ifdef _OPENMP
                int tid = omp_get_thread_num();
#else
                int tid = 0;
#endif
                uint64_t wseed = cfg.seed + 10000ULL + static_cast<uint64_t>(round) * 97ULL +
                                 static_cast<uint64_t>(tid) * 131ULL;

                // Mix of Shrink-Strip Sparrow GLS (heavily exploiting tightest overflow seeds!)
                // and Direct Insert GLS (working directly at fixed L from base_items).
                bool use_direct = (w_threads == 1) ? ((round % 4) == 3) : ((tid % 4) == 3);
                if (base_items.empty()) use_direct = false;

                if (!use_direct) {
                    // Mode 3A: Sparrow Shrink-Strip GLS!
                    std::vector<PlacedItem> seed_items;
                    double seed_len = 0.0;
                    bool have_seed = false;

                    // Prioritize attacking the tightest OverflowSeeds with multiple parallel seeds & shrink schedules!
                    if (!target_seeds.empty() && ((tid % 2) == 0 || round == 0)) {
                        size_t pick = static_cast<size_t>((tid / 2 + round) % std::min<size_t>(3, target_seeds.size()));
                        seed_items = target_seeds[pick].items;
                        seed_len = target_seeds[pick].used_length;
                        have_seed = true;
                    } else {
                        // Build a fresh randomized Goldilocks global multi-set strip for n_target!
                        strategies::ConstructiveOptions copt;
                        static constexpr strategies::PieceOrderMode kOrders[5] = {
                            strategies::PieceOrderMode::RandomizedArea,
                            strategies::PieceOrderMode::AreaDesc,
                            strategies::PieceOrderMode::MaxDimDesc,
                            strategies::PieceOrderMode::ConcaveLargeFirst,
                            strategies::PieceOrderMode::BBoxAreaDesc
                        };
                        static constexpr strategies::PlacementScoreMode kScores[5] = {
                            strategies::PlacementScoreMode::MinMaxXBottom,
                            strategies::PlacementScoreMode::WallHugMinMaxX,
                            strategies::PlacementScoreMode::MinMaxXAlternating,
                            strategies::PlacementScoreMode::MinMinXBottom,
                            strategies::PlacementScoreMode::MinMaxXTop
                        };
                        static constexpr double kYWeights[4] = {0.06, 0.08, 0.11, 0.04};
                        copt.order_mode = kOrders[(tid + round) % 5];
                        copt.score_mode = kScores[(tid * 2 + round) % 5];
                        copt.y_weight = kYWeights[(tid + round) % 4];
                        copt.prefer_horizontal = ((tid + round) % 5 == 3);
                        copt.use_mated_pairs = ((tid + round) % 3 != 2);
                        copt.angle_level = 0;
                        copt.y_tracks = 22;
                        copt.enable_pockets = true;
                        copt.enable_angle_nestle = true;
                        copt.pair_mate_180 = ((tid % 2) == 0);
                        copt.seed = wseed;

                        Solution strip_sol;
                        if (strategies::run_global_multiset_constructive(
                                spec, models, ctx, n_target, -1.0, copt, timer, strip_sol, seed_len, &mated_pairs)) {
                            seed_items = std::move(strip_sol.items);
                            have_seed = true;
                            if (seed_len <= spec.L - cfg.boundary_margin + 1e-9) {
                                try_commit(std::move(strip_sol), "gls_strip_init");
                                have_seed = false;
                            }
                        }
                    }

                    if (have_seed && !timer.expired() &&
                        atomic_best_n.load(std::memory_order_relaxed) < n_target) {
                        static constexpr double kShrinks[3] = {0.006, 0.010, 0.014};
                        strategies::GlsOptions gopt;
                        gopt.max_iters_per_step = (seed_items.size() <= 150) ? 14000 : 10000;
                        gopt.initial_shrink_frac = kShrinks[(tid + round) % 3];
                        gopt.min_shrink_frac = 0.0008;
                        gopt.seed = wseed + 7;

                        if (strategies::run_shrink_strip_gls(
                                spec, models, ctx, n_target, spec.L, gopt, timer, round_budget,
                                seed_items, seed_len, &atomic_best_n)) {
                            Solution sol;
                            sol.n_sets = n_target;
                            sol.items = std::move(seed_items);
                            try_commit(std::move(sol), "gls_shrink_strip");
                        } else {
                            {
                                std::lock_guard<std::mutex> lk(metric_mu);
                                if (seed_len < round_min_L) round_min_L = seed_len;
                            }
                            if (seed_len < spec.L * 1.15) {
                                add_overflow_seed(n_target, seed_len, std::move(seed_items));
                            }
                        }
                    }
                } else {
                    // Mode 3B: Direct Insert + GLS + Ruin & Recreate at fixed L!
                    strategies::GlsOptions gopt;
                    gopt.max_iters_per_step = (base_items.size() <= 120) ? 3500 : 2200;
                    gopt.seed = wseed + 19;
                    std::vector<PlacedItem> cand_items;
                    double min_pen = std::numeric_limits<double>::infinity();
                    if (strategies::run_direct_insert_gls(
                            spec, models, ctx, n_target, base_items, gopt, timer, round_budget,
                            cand_items, &atomic_best_n, &min_pen)) {
                        Solution sol;
                        sol.n_sets = n_target;
                        sol.items = std::move(cand_items);
                        try_commit(std::move(sol), "gls_direct");
                    } else {
                        std::lock_guard<std::mutex> lk(metric_mu);
                        if (min_pen < round_min_pen) round_min_pen = min_pen;
                    }
                }
            }

            // Update Smart Early-Stop progress trackers after this round:
            // Require meaningful relative Shrink-Strip progress (>= max(2 mm, 5% of remaining excess))
            // or genuine near-feasible Direct-GLS progress (< 25 mm residual overlap & >= 15% drop).
            double after_sec = timer.elapsed_sec();
            if (atomic_best_n.load(std::memory_order_relaxed) >= n_target) {
                last_progress_sec = after_sec;
            } else {
                bool had_prev_L = std::isfinite(best_seen_L);
                double cur_excess = had_prev_L ? std::max(0.0, best_seen_L - spec.L) : 0.0;
                double sig_delta = std::max(2.0, 0.05 * cur_excess);
                if (had_prev_L && round_min_L < best_seen_L - sig_delta) {
                    best_seen_L = round_min_L;
                    last_progress_sec = after_sec;
                } else if (round_min_L < best_seen_L) {
                    best_seen_L = round_min_L;
                }
                if (round_min_pen < 25.0 && round_min_pen < best_direct_pen * 0.85) {
                    best_direct_pen = round_min_pen;
                    last_progress_sec = after_sec;
                } else if (round_min_pen < best_direct_pen) {
                    best_direct_pen = round_min_pen;
                }
            }

            ++round;
        }
    }

    // Stop heartbeat thread cleanly before writing final progress line
    solve_done.store(true, std::memory_order_relaxed);
    if (heartbeat_thread.joinable()) {
        heartbeat_thread.join();
    }

    // Ensure output file is ALWAYS written even if n == 0 (unless an earlier phase already wrote it)
    if (!output_written && ph.commit_floor == 0) {
        std::string err;
        write_solution_json_atomic(cfg.output_path, spec, models, best_sol, &err);
    }

    // Committed layouts were already verified exactly in try_commit (BUG-04: do not pay for a
    // second full verification of a 100k-piece layout); only the empty layout is checked here.
    auto final_rep = (best_sol.n_sets > 0)
                         ? best_verif
                         : verify_solution_exact(spec, models, best_sol, kDefaultClearance, true, &ctx.rotation);

    summary.best_solution = std::move(best_sol);
    summary.elapsed_sec = timer.elapsed_sec();
    summary.verified = final_rep.valid;
    summary.min_pair_distance = final_rep.min_pair_distance;
    summary.max_rigid_error = final_rep.max_rigid_error;
    return summary;
}

bool any_piece_needs_zero_margin(const ProblemSpec& spec, const SolverConfig& cfg) {
    const bool ortho90 = (cfg.rotation_mode == RotationMode::Ortho90);
    for (int i = 0; i < static_cast<int>(spec.pieces.size()); ++i) {
        if (spec.pieces[i].quantity <= 0) continue;
        PieceModel m = build_piece_model(i, spec.pieces[i], ortho90);
        if (!piece_fits_in_sheet(m, spec.L, spec.W, cfg.boundary_margin, ortho90) &&
            piece_fits_in_sheet(m, spec.L, spec.W, 0.0, ortho90)) {
            return true;
        }
    }
    return false;
}

} // namespace

SolveSummary solve_problem(const ProblemSpec& spec, const SolverConfig& cfg) {
    const auto t0 = std::chrono::steady_clock::now();
    auto elapsed = [&]() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    };
    const double T = cfg.time_limit_sec;

    // Exact-fit config: touching the fabric edge is legal and the checker accepts gaps >= 1 - 1e-6,
    // so a 1.0 mm clearance with zero margin is still valid; every commit is re-verified exactly.
    SolverConfig tight = cfg;
    tight.boundary_margin = 0.0;
    tight.clearance_safe = kDefaultClearance;

    auto finish = [&](SolveSummary s) {
        s.elapsed_sec = elapsed();
        ProgressLogger final_log(cfg.progress_jsonl_path, false);
        final_log.log(static_cast<int64_t>(s.elapsed_sec * 1000.0), s.best_solution.stage, s.best_solution.n_sets,
                      s.best_solution.waste_area, s.best_solution.utilization, true);
        return s;
    };
    auto take_better = [](SolveSummary& best, SolveSummary cand) {
        if (cand.verified && cand.best_solution.n_sets > best.best_solution.n_sets) best = std::move(cand);
    };
    auto interrupted = []() { return global_interrupt_flag().load(std::memory_order_relaxed); };

    // BUG-03: a piece that only fits with zero boundary margin (e.g. r = 750 on W = 1500) would be
    // declared impossible (n = 0); solve the whole problem in exact-fit mode instead.
    if (any_piece_needs_zero_margin(spec, cfg)) {
        return finish(solve_phase(spec, tight, PhaseOptions{}));
    }

    PhaseOptions ph;
    double set_area = 0.0;
    for (int i = 0; i < static_cast<int>(spec.pieces.size()); ++i) {
        if (spec.pieces[i].quantity <= 0) continue;
        set_area += build_piece_model(i, spec.pieces[i], false).area * spec.pieces[i].quantity;
    }
    const double n_max_est = (set_area > 1e-12) ? std::floor(spec.L * spec.W / set_area) : 0.0;

    // Main search, keeping a slice of the budget for the exact-fit rescue below. Safety margins
    // only cost whole sets when few sets fit (n_max <= 12); large sets keep the full budget.
    // BUG-12: "Fast" must stay instant, so it never pays for the rescue pass.
    const bool rescue_worth_it =
        cfg.strategy != StrategyMode::Fast && n_max_est > 0.0 && n_max_est <= 12.0;
    const double rescue_budget = (T >= 1.0 && rescue_worth_it) ? std::clamp(0.12 * T, 0.3, 3.0) : 0.0;
    const double overall_hard = SolveTimer(T).hard_limit_sec();

    SolverConfig main_cfg = cfg;
    main_cfg.time_limit_sec = std::max(0.05, T - elapsed() - rescue_budget);
    if (cfg.strategy == StrategyMode::Fast) {
        // BUG-12: single constructive calls only watch the hard deadline, not tier1_limit, so cap
        // the whole Fast run (~1.4 s internal deadline) instead of only the recipe start time.
        main_cfg.time_limit_sec = std::min(main_cfg.time_limit_sec, 1.6);
    }
    SolveSummary best = solve_phase(spec, main_cfg, ph);
    ph.truncate_progress = false;

    // BUG-03 rescue: safety margins (1.0002 mm gap, 0.0001 mm border) lose sets on exact-fit
    // layouts (e.g. 2 x 100 mm + 1 mm gap on W = 201). Retry quickly with exact-fit spacing.
    // Rescue must end inside the overall safety deadline, not just inside T.
    const double left = overall_hard - elapsed();
    if (!interrupted() && rescue_budget > 0.0 && left >= 0.25 && best.n_max > 0 &&
        best.best_solution.n_sets < best.n_max) {
        SolverConfig rescue = tight;
        rescue.strategy = StrategyMode::Fast;
        rescue.time_limit_sec = left;
        ph.commit_floor = best.best_solution.n_sets;
        ph.ts_offset_ms = static_cast<int64_t>(elapsed() * 1000.0);
        take_better(best, solve_phase(spec, rescue, ph));
    }
    return finish(std::move(best));
}

} // namespace nesting
