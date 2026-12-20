#pragma once

#include "constraints/constraints.hpp"
#include "core/timer.hpp"
#include "core/types.hpp"
#include "geometry/piece.hpp"
#include "strategies/block_tiling.hpp"

#include <atomic>
#include <cstdint>
#include <vector>

namespace nesting::strategies {

struct GlsOptions {
    int max_iters_per_step = 4000;
    double initial_shrink_frac = 0.015;
    double min_shrink_frac = 0.0015;
    uint64_t seed = 42;
};

// Compress a feasible layout on [0, L_init] x [0, W] as short as possible (down to L_target if > 0)
// using Sparrow-style Shrink-Strip + Guided Local Search + continuous (x,y,theta) descent + Ruin&Recreate.
// Returns true if achieved feasible layout with used_length <= L_target (when L_target > 0).
// Always updates `io_items` and `io_used_length` to the shortest verified feasible layout found.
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
                          const std::atomic<int>* external_best_n = nullptr);

// Direct feasibility GLS at fixed L: starts from `base_items` (n_target - 1 sets),
// compacts leftward, inserts 1 new complete set at minimum-collision positions,
// and runs GLS + SA + Ruin&Recreate to drive total overlap/clearance violation to 0.
bool run_direct_insert_gls(const ProblemSpec& spec,
                           const std::vector<PieceModel>& models,
                           const ConstraintContext& ctx,
                           int n_target,
                           const std::vector<PlacedItem>& base_items,
                           const GlsOptions& opts,
                           const SolveTimer& timer,
                           double local_budget_sec,
                           std::vector<PlacedItem>& out_items,
                           const std::atomic<int>* external_best_n = nullptr,
                           double* out_best_pen = nullptr);

// Tier 4 Safety Polish: micro-separation pass to ensure extra safety margin >= g_safe + 1e-4
// and clean boundary inset before running the independent Internal Exact Verifier.
bool polish_solution_safety(const ProblemSpec& spec,
                            const std::vector<PieceModel>& models,
                            const ConstraintContext& ctx,
                            Solution& io_sol);

} // namespace nesting::strategies
